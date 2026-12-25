// ft-hook: the guards tell quoted texts, comments and here-docs apart as bash does, so that none of them hides an edit
// that runs, and none makes a harmless command look like one.
#include "hookChecks.h"

namespace {
	const Strings FT_GUARD = {"ftGuard"};
	const std::string EDIT = "sed -i 's/a/b/' f";
	const std::string PLAIN_EDIT = "sed -i s/a/b/ f";
	const std::string IN_PLACE = "in-place file editing";

	void denyAll(testCase& test, const Strings& commands, const std::string& words = IN_PLACE) {
		const hookChecks checks(test, {builtPrograms::path("ft-hook")});
		for(const std::string& command : commands) {
			checks.denies("denied: " + command, FT_GUARD, hookChecks::bash(command), words);
		}
	}

	void allowAll(testCase& test, const Strings& commands) {
		const hookChecks checks(test, {builtPrograms::path("ft-hook")});
		for(const std::string& command : commands) {
			checks.isQuiet("allowed: " + command, FT_GUARD, hookChecks::bash(command));
		}
	}

	void apostrophesBeforeSearches(testCase& test) {
		denyAll(test, {
			"# don't\nbash -c 'cd p; grep x f' && " + EDIT,
			"ls # what's here\nbash -c 'cd p; grep x f' && " + EDIT,
			"cat <<'EOF'\ndon't\nEOF\nbash -c 'cd p; grep x f' && " + EDIT,
			"# don't\necho 'a | grep x f' > n; " + EDIT,
			"# don't\nfind . -exec sh -c 'cat f | grep x' \\; ; " + EDIT,
			"echo $'it\\'s'; bash -c 'cd p; grep x f' && " + EDIT,
			"echo \"${x:-it's}\"; bash -c 'cd p; grep x f' && " + EDIT,
		});
		allowAll(test, {
			"# Don't count docs\ngrep -rn 'sed -i' src",
			"cat <<'EOF'\ndon't\nEOF\ngrep -rn 'sed -i' src",
			"python3 - <<'EOF'\n# don't\nEOF\ngrep -rn 'sed -i' src",
			"bash -c 'cd p; grep \"sed -i\" f'",
			"bash <<'EOF'\n# don't\ngrep 'sed -i' f\nEOF",
			"cat <<'EOF' | sudo bash\ngrep 'sed -i' f\nEOF",
			"docker exec -i web bash <<'EOF'\ngrep 'sed -i' f\nEOF",
		});
	}

	void apostrophesBeforeSsh(testCase& test) {
		const std::string remote = "ssh h bash <<'EOF'\n" + PLAIN_EDIT + "\nEOF";
		allowAll(test, {
			"cat <<'EOF' > /dev/null\nIt's\nEOF\n" + remote,
			"cat <<'EOF' | mail me\ndon't\nEOF\n" + remote,
			"psql <<'EOF'\nselect 'it''s, don''t' -- don't\nEOF\n" + remote,
			"ssh h bash <<'EOF'\nls\nEOF\ncat <<'X'\nI'm done\nX\n" + remote,
			"ls;# don't\n" + remote,
			"(# don't\n" + remote + "\n)",
			"echo $'it\\'s'\n" + remote,
			"x='a\nb' " + remote,
		});
	}

	void sshInAQuotedText(testCase& test) {
		denyAll(test, {
			"git commit -m 'Fix deploy\n\nssh now runs first' && " + EDIT,
			"git commit -m \"Fix deploy\n\nssh now runs first\" && sed -i \"s/a/b/\" f",
			"git commit -m 'Fix deploy\n\nssh now runs first'\n" + EDIT,
			"bash -c 'cd p; ssh h ls' && " + EDIT,
			"bash -c \"cd p; ssh h ls\" && sed -i \"s/a/b/\" f",
			"echo 'a; ssh h ls' && " + EDIT,
			"bash -c \"ssh h ls; $(" + PLAIN_EDIT + ")\"",
		});
		allowAll(test, {"bash -c 'cd p; ssh h \"" + PLAIN_EDIT + "\"'"});
	}

	void hereDocsBesideSsh(testCase& test) {
		const std::string text = "\n" + PLAIN_EDIT + "\nEOF";
		denyAll(test, {
			"ssh h ls; bash <<'EOF'" + text,
			"ssh h ls && python3 - <<'EOF'\nopen('f','w')\nEOF",
			"ssh h ls # <<EOF" + text,
			"ssh h ls # see <<'EOF'" + text,
			"ssh h ls | bash <<'EOF'" + text,
			"bash <<'EOF' | ssh h cat" + text,
			"cat <<'EOF' | bash | ssh h cat" + text,
			"cat <<'EOF' | (bash) | ssh h cat" + text,
			"cat <<EOF | ssh h bash\nls\n$(" + PLAIN_EDIT + ")\nEOF",
			"cat <<EOF | ssh h bash\n`" + PLAIN_EDIT + "`\nEOF",
			"ssh h bash <<EOF\n\"it's $(" + PLAIN_EDIT + ")\"\nEOF",
		});
		allowAll(test, {
			"cat <<'EOF' | envsubst | ssh h bash" + text,
			"cat <<'EOF' |\n" + PLAIN_EDIT + "\nEOF\nssh h bash",
			"ssh h bash <<EOF\nls \\\nEOF\n" + PLAIN_EDIT + "\nEOF",
			"ssh h bash <<EOF\n$(date)\nEOF\ngrep 'sed -i' f",
		});
	}

	void whatBashRuns(testCase& test) {
		denyAll(test, {
			"grep x \"${y:-$(" + PLAIN_EDIT + ")}\"",
			"grep x \"$(echo \"$(" + PLAIN_EDIT + ")\")\"",
			"grep x <(" + PLAIN_EDIT + ")",
			"grep x `" + PLAIN_EDIT + "`",
			"grep x $((1 + $(" + PLAIN_EDIT + ")))",
			"bash <<EOF\ngrep '$(" + PLAIN_EDIT + ")' y\nEOF",
			"grep x \"${ " + PLAIN_EDIT + "; }\"",
			"grep x <<EOF\n$(" + PLAIN_EDIT + ")\nEOF",
			"case $x in a) grep y f;; esac; " + PLAIN_EDIT,
			"x=$(case a in a) grep y f;; esac; " + PLAIN_EDIT + ")",
			"grep x f &> log; " + PLAIN_EDIT,
			"echo `grep x f`; " + PLAIN_EDIT,
			"grep $'a\\'; grep b' f; " + PLAIN_EDIT,
		});
	}

	void placesOfACall(testCase& test) {
		allowAll(test, {
			"f() { ssh \"$1\" 'sed -i x f'; }; f host",
			"f() { grep -rn 'sed -i' \"$1\"; }; f src",
			"case $x in a) ssh a 'sed -i x f';; esac",
			"case $x in\n(a) grep 'sed -i' f;;\nb|c) grep 'sed -i' g;;\nesac",
			"n=\"$(grep -c 'sed -i' f)\"; echo $n",
			"n=`grep -c 'sed -i' f`",
			"[ -n \"$(grep -rl 'sed -i' src)\" ] && echo yes",
			"n=$(case a in a) grep 'sed -i' f;; esac)",
			"if ! grep -q 'sed -i' f; then ssh h 'sed -i x f'; fi",
			"[[ $a =~ ^(x|y)$ ]] && grep 'sed -i' f",
			"for ((i = 0; i < 3; i++)); do grep 'sed -i' f$i; done",
			"a=(x y) # it's\ngrep 'sed -i' f",
			"git -c color.ui=never grep 'sed -i'",
			"2>/dev/null grep -r 'sed -i' src",
			"zgrep 'sed -i' a.gz",
			"rg == -e 'sed -i' src",
			"echo ${#a} ${a#b} $# && grep 'sed -i' f",
		});
	}

	void comments(testCase& test) {
		allowAll(test, {"ls # replaces sed -i s/a/b/ f", "cat <<'EOF' # shown, not > saved\nx\nEOF"});
		denyAll(test, {"echo a#b; " + EDIT, "echo '#'; " + EDIT, "echo \\# " + EDIT, "ls # x \\\n" + EDIT,
			"echo $(ls # it's )\n) && " + EDIT});
	}

	void messagesAndPayloads(testCase& test) {
		const std::string message = " <<'EOF'\nStop using sed -i here, don't\nEOF";
		allowAll(test, {
			"git commit -m \"$(cat" + message + "\n)\"",
			"git add a && git commit -q -m \"$(cat" + message + "\n)\" && git status",
			"git add a # stage\ngit commit -F -" + message,
			"cd \"$(git rev-parse --show-toplevel)\" && git commit -F -" + message,
			"cat <<'X'\nit's\nX\nFT_CLI=1 ft write a.sh <<'EOF'\nsed -i x f\nEOF",
		});
		denyAll(test, {
			"git commit -m \"$(cat <<'EOF' | bash\n" + PLAIN_EDIT + "\nEOF\n)\"",
			"git commit -m \"$(bash <<'EOF'\n" + PLAIN_EDIT + "\nEOF\n)\"",
			"git commit -m \"$(cat <<EOF\n$(" + PLAIN_EDIT + ")\nEOF\n)\"",
			"echo \"$(cat <<'EOF'\n" + PLAIN_EDIT + "\nEOF\n)\" | bash",
			"git commit -m \"$(cat" + message + "\n)\" && " + EDIT,
		});
		denyAll(test, {"git commit -m \"$(cat <<'EOF' > f.txt\nx\nEOF\n)\"", "cat <<'A-B'>f.txt\nx\nA-B"},
			"here-doc redirect");
	}

	void pythonWithVariables(testCase& test) {
		const std::string code = "S=\"open('f','w').write('x')\"; ";
		denyAll(test, {
			code + "python3 -c \"import os; $S\"",
			code + "T=1; python3 -c \"$T$S\"",
			code + "python3 -c \"${S:-}\"",
			code + "python3 -c \"${S}\"",
			code + "python3 -c 'import os;'\"$S\"",
			code + "python3 -c \"$(echo \"$S\")\"",
			code + "python3 <<EOF\n$S\nEOF",
			"B=\"os.remove('f')\"; python3 -c \"import os\n$B\"",
		});
		allowAll(test, {
			"python3 -c 'print(\"$S\")'; echo \"open('f','w')\"",
			"python3 -c 'print(1)' \"$f\"; echo \"open('f','w')\"",
			"python3 - <<'EOF'\nprint('$S')\nEOF\necho \"open('f','w')\"",
			"python3 -c \"$S\" && grep -rn \"os.remove\" src",
		});
	}

	void pythonInHereDocs(testCase& test) {
		denyAll(test, {
			"python3 - <<'EOF'\nif rg > 0: open('f','w')\nEOF",
			"python3 - <<'EOF'\ngrep  += [open('f', 'w')]\nEOF",
			"python3 - <<'EOF'\nx = [\n  grep ,open('f','w')]\nEOF",
			"cat <<'A'; python3 - <<'B'\nx\nB\ny\nA\nopen('f','w').write('x')\nB",
			"bash -c \"python3 - <<'EOF'\nopen('f','w')\nEOF\"",
			"cat <<'EOF' | bash\npython3 -c \"open('f','w')\"\nEOF",
		});
		allowAll(test, {
			"cat <<'A'; python3 - <<'B'\nuse open('f','w')\nA\nprint(1)\nB",
			"python3 - <<'A'; cat <<'B'\nprint(1)\nA\nuse open('f','w')\nB",
		});
	}

	void editsByOtherSpellings(testCase& test) {
		denyAll(test, {"\"sed\" -i s/a/b/ f", "'sed' -i s/a/b/ f", "sed s/a/b/ &>log -i f"});
	}

	// Each would take minutes if a part of it were read again for every other one.
	void longCommands(testCase& test) {
		const hookChecks checks(test, {builtPrograms::path("ft-hook")});
		const std::string edit = "; " + PLAIN_EDIT;
		const std::vector<std::pair<std::string, std::string>> commands = {
			{"python with variables", text::repeat("python -c \"$S\"; ", 20000) + edit},
			{"python with here-docs", text::repeat("python - <<A; ", 20000) + "\n" + text::repeat("A\n", 20000) + edit},
			{"python in quotes", "echo '" + text::repeat("python - <<A; ", 20000) + "'" + edit},
			{"ssh in ssh", text::repeat("ssh h $(", 20000) + "x" + text::repeat(")", 20000) + edit},
			{"cat for ssh", text::repeat("cat a | ", 50000) + "ssh h x" + edit},
			{"here-docs for shells", text::repeat("bash <<A\nx\nA\n", 20000) + edit},
			{"here-docs in here-docs", text::repeat("bash <<A\n", 20000) + edit},
			{"open quotes", "echo " + text::repeat("\"$(", 50000) + edit},
			{"open braces", "echo " + text::repeat("${a:-", 50000) + edit},
			{"open arithmetic", "echo " + text::repeat("$((", 50000) + edit},
			{"cases", text::repeat("case a in a) grep x f;; esac; ", 20000) + edit},
			{"comments", text::repeat("ls # don't\n", 50000) + edit},
		};
		for(const auto& [what, command] : commands) {
			const Json answer = checks.soonAnswerTo(what, FT_GUARD, hookChecks::bash(command));
			test.check("an edit is found behind " + what, text::contains(answer.plain(), IN_PLACE), answer.plain());
		}
	}

	// None of them may end the hook in another way than with an answer.
	void unfinishedCommands(testCase& test) {
		const hookChecks checks(test, {builtPrograms::path("ft-hook")});
		const std::string whole = "ssh h \"$(a `b` ${c:-'d'} $((1)))\" <<-'E' 2>&1 "
			"| grep $'\\'' <(x) &>y # z\n\tE\na=(b) \\\n;;";
		const std::size_t length = whole.size();
		for(std::size_t end = 0; end <= length; end++) {
			for(const std::string& part : {whole.substr(0, end), whole.substr(end)}) {
				checks.isQuiet("a piece of a command: " + part, FT_GUARD, hookChecks::bash(part));
				checks.denies("an edit before it: " + part, FT_GUARD, hookChecks::bash(EDIT + "\n" + part), IN_PLACE);
			}
		}
	}

	void searchesOfUgrep(testCase& test) {
		const hookChecks checks(test, {builtPrograms::path("ft-hook")});
		checks.denies("the value of -g is no option", {"searchGuard"}, hookChecks::bash("ug -g -P 'a{0,220}' f"),
			"search-guard");
		checks.isQuiet("a comment is no pattern", {"searchGuard"}, hookChecks::bash("ug x f # a{0,220}"));
	}

	const testGroup GROUP("hooks", {{"apostrophes before searches", apostrophesBeforeSearches},
		{"apostrophes before ssh", apostrophesBeforeSsh}, {"ssh in a quoted text", sshInAQuotedText},
		{"which here-docs ssh gets", hereDocsBesideSsh}, {"what bash runs in arguments", whatBashRuns},
		{"places of a call", placesOfACall}, {"comments", comments}, {"messages and payloads", messagesAndPayloads},
		{"python with variables", pythonWithVariables}, {"python in here-docs", pythonInHereDocs},
		{"edits by other spellings", editsByOtherSpellings}, {"long commands of many parts", longCommands},
		{"unfinished commands", unfinishedCommands}, {"options and comments of ugrep", searchesOfUgrep}});
}
