// ft-hook: places where bash reads a command in a way of its own. A guard that reads one of them otherwise takes an
// edit that runs for a comment, a quoted text or work of another machine.
#include "hookChecks.h"

namespace {
	const Strings FT_GUARD = {"ftGuard"};
	const std::string EDIT = "sed -i s/a/b/ f";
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

	void hashesInPatterns(testCase& test) {
		const std::string condition = "[[ $l =~ ^(#|$) ]]";
		denyAll(test, {
			condition + " && " + EDIT,
			"if [[ \"$line\" =~ ^[[:space:]]*(#.*)?$ ]]; then continue; fi; " + EDIT,
			"[[ $l =~ (#|x) ]] && " + EDIT,
			"[[ $l == @(#*|x) ]] && " + EDIT,
			"[[ $l =~ #x ]] && " + EDIT,
			"[[ ( $l == x ) && $l != \\#* ]] && " + EDIT,
			"shopt -s extglob; rm -f !(#*); " + EDIT,
			"ls @(#*|b); " + EDIT,
			"ls ?(a|(#b)); " + EDIT,
			"a=([x #y]=1); " + EDIT,
			"a[x #y]=1; " + EDIT,
			"[[ $a == b # ]] && grep '\n]] && " + EDIT + " #'",
		});
		denyAll(test, {condition + " || cat <<'EOF' > f.txt\nx\nEOF"}, "here-doc redirect");
		denyAll(test, {condition + " && python3 -c \"open('f','w')\""});
		denyAll(test, {condition + " && FT_CLI=0 ft write x"}, "not through the ft command line");
		const hookChecks checks(test, {builtPrograms::path("ft-hook")});
		checks.denies("a search behind such a pattern", {"searchGuard"},
			hookChecks::bash(condition + " || ug 'a{0,220}' f"), "search-guard");
		allowAll(test, {
			"a=(x # it's " + EDIT + "\ny)",
			condition + " && grep 'sed -i' f",
			"[[ $a == b && ( -f x || $c < d ) ]] && grep 'sed -i' f # it's",
			"[[ $a == *.@(c|h) ]] || ssh h '" + EDIT + "'",
			"[[ -n $a\n&& -n $b ]] && ssh h '" + EDIT + "'",
			"if [[ $a =~ ^[a-z]+$ ]]; then ssh h '" + EDIT + "'; fi",
			"m[$i]=x; m[\"$k\"]=y; ssh h '" + EDIT + "'",
		});
	}

	void backslashesInBackticks(testCase& test) {
		denyAll(test, {
			"x=`grep foo \\`" + EDIT + "\\``",
			"x=`grep \"\\$(" + EDIT + ")\" f`",
			"x=\"`grep \\\"\\`" + EDIT + "\\`\\\" f`\"",
			"x=`ssh h bash <<EOF\n\\`" + EDIT + "\\`\nEOF\n`",
			"x=`ssh h bash <<EOF\n\\$(" + EDIT + ")\nEOF\n`",
		});
		allowAll(test, {"x=`grep 'sed -i' f`", "x=\"`ssh h 'sed -i x f'`\""});
	}

	void quotesInBraces(testCase& test) {
		allowAll(test, {
			"v=\"${v//'\"'/}\"; ssh h '" + EDIT + "'",
			"x=\"${x%'\"'}\"; ssh h \"" + EDIT + "\"",
			"name=${name//$'\\''/}; ssh h '" + EDIT + "'",
			"name=\"${name//$'\\''/}\"; ssh h '" + EDIT + "'",
			"x=${x#\"'\"}; ssh h '" + EDIT + "'",
			"x=\"${x:-'}'}\"; ssh h '" + EDIT + "'",
		});
		denyAll(test, {
			"grep \"${x#'\"'}\" f; { " + EDIT + "; }; echo '\"' # it's",
			"grep \"${x:-'$(" + EDIT + ")'}\" f",
			"grep $((a['$(" + EDIT + ")'])) f",
			"grep x <<EOF\n${x:-'$(" + EDIT + ")'}\nEOF",
		});
	}

	void messagesOfACommitAlone(testCase& test) {
		const std::string text = "\"$(cat <<'EOF'\n" + EDIT + "\nEOF\n)\"";
		denyAll(test, {
			"GIT_EDITOR=" + text + " git commit",
			"git -c core.editor=" + text + " commit",
			"git -c core.editor=" + text + " commit -m x",
			"git commit --template " + text,
			"git commit -m x " + text,
		});
		allowAll(test, {
			"git commit -m " + text,
			"git commit -qm " + text + " -- f",
			"git commit --message " + text,
			"git commit --message=" + text,
			"git commit -m x -m " + text,
		});
	}

	void endsOfHereDocs(testCase& test) {
		denyAll(test, {
			"ssh h bash <<EOF\nls\nEO\\\nF\n" + EDIT + "\nEOF",
			"ssh h bash <<EOF\n\\\nEOF\n" + EDIT + "\nEOF",
			"ssh h bash <<-EOF\n\tEO\\\nF\n" + EDIT + "\nEOF",
			"ssh h bash <<$'EOF'\nls\nEOF\n" + EDIT + "\n$EOF",
			"ssh h bash <<$\"EOF\"\nls\nEOF\n" + EDIT + "\n$EOF",
		});
		allowAll(test, {
			"ssh h bash <<'EOF'\nEO\\\nF\n" + EDIT + "\nEOF",
			"ssh h bash <<EOF\nx\\\\\\\nEOF\n" + EDIT + "\nEOF",
			"ssh h bash <<$'EOF'\n" + EDIT + "\nEOF",
		});
	}

	// The scanner does not follow bash here. What stands in such a part or behind it is judged as it is.
	void partsNobodyRead(testCase& test) {
		denyAll(test, {
			"x=$((date); ls # it's\n" + EDIT + ")",
			"!(ls # '\n" + EDIT + "); grep '",
			"x=$[1<<2]\nssh h ls; " + EDIT + "\n2]",
			"grep \"$(cat <<EOF)\" f\n" + EDIT + "\nEOF",
		});
	}

	void wordsThatOpenACase(testCase& test) {
		denyAll(test, {
			"grep \"$(function g { case a in a) " + EDIT + ";; esac; }; g)\" f",
			"grep \"$(case a in b|case) ls;; (a) " + EDIT + ";; esac)\" f",
			"echo \"$(case a in esac)\"; " + EDIT + "; echo \")\"",
		});
		allowAll(test, {
			"function g { grep 'sed -i' f; }; g",
			"x=$(case a in b|case) ls;; (a) ssh h '" + EDIT + "';; esac)",
			"case a\nin\na) ;;\nb) grep 'sed -i' f;;\nesac",
		});
	}

	void namesInQuotes(testCase& test) {
		allowAll(test, {"echo 'sed' -i", "echo \"perl\" -i.bak x", "ls; printf '%s' 'sed' -i"});
		denyAll(test, {"'sed' -i s/a/b/ f", "x=1 \"sed\" -i s/a/b/ f", "ls && sudo 'sed' -i s/a/b/ f",
			"ls | xargs 'sed' -i s/a/b/", "echo 'sed' -i s/a/b/ f | sh", "$(echo 'sed' -i s/a/b/ f)",
			"{ echo 'sed' -i s/a/b/ f; } | bash", "eval \"$(echo 'sed' -i s/a/b/ f)\"",
			"[[ $a == b # x\n]]; 'sed' -i s/a/b/ f"});
	}

	void optionsWithLongNames(testCase& test) {
		allowAll(test, {
			"find . -print0 | xargs -0 --max-procs 4 grep -l 'sed -i'",
			"xargs --max-args 1 --delimiter , --arg-file list grep -n 'sed -i'",
			"xargs --max-procs=4 --replace grep 'sed -i' {}",
			"xargs --max-lines grep 'sed -i'",
			"sudo --user deploy --group www ssh h '" + EDIT + "'",
			"env --unset A --chdir /x git grep 'sed -i'",
			"timeout --signal KILL --kill-after 5 10 grep 'sed -i' .",
			"nice --adjustment 5 ssh h '" + EDIT + "'",
			"stdbuf --output L grep 'sed -i' f",
			"ionice -c 3 ssh h '" + EDIT + "'",
		});
		denyAll(test, {
			"xargs --max-procs 4 " + EDIT,
			"xargs --max-lines " + EDIT,
			"xargs --max-args ssh " + EDIT,
			"timeout --foreground 5 " + EDIT,
			"sudo --user ssh " + EDIT,
			"env --chdir grep " + EDIT,
		});
	}

	void escapesInATextForAShell(testCase& test) {
		allowAll(test, {
			"bash -c \"cd /x && ssh h \\\"" + EDIT + "\\\"\"",
			"bash -c \"cd /x; grep -rn \\\"sed -i\\\" .\"",
			"sudo sh -ec \"grep \\\"sed -i\\\" \\$HOME/f\"",
			"x=\"$(bash -c \"grep \\\"sed -i\\\" f\")\"",
		});
		denyAll(test, {
			"bash -c \"cd /x && sed -i \\\"s/a/b/\\\" f\"",
			"bash -c \"ssh h \\\"ls\\\"; " + EDIT + "\"",
			"bash -c \"grep \\\"$x\\\"; " + EDIT + "\"",
			"bash -c \"grep \\\"\\$(" + EDIT + ")\\\" f\"",
			"bash -c \"ssh h \\\\\\\"; " + EDIT + "; echo \\\\\\\"\"",
			"bash -c 'bash -c \"ssh h \\\"ls\\\"; " + EDIT + "\"'",
			"bash -c \"python3 -c \\\"open(\\\\\\\"f\\\\\\\",\\\\\\\"w\\\\\\\")\\\"\"",
			"bash -c \"ssh h \\\"$d\\\" '" + EDIT + "'\"",
		});
		denyAll(test, {"cat <<'EOF' | sudo sh -c \"cat > \\\"/etc/motd\\\"\"\nx\nEOF"}, "here-doc redirect");
	}

	void outputOfAProgramWithAHereDoc(testCase& test) {
		const std::string text = "\nprint(1)\nEOF";
		allowAll(test, {
			"python3 - <<'EOF' | tee out.txt" + text,
			"psql <<'EOF' 2>&1 | tee -a run.log" + text,
			"cd /x && timeout 60 php -d x=1 <<'EOF' 2>&1 | grep -v x | tee run.log" + text,
			"sudo mysql shop <<EOF | tee out.txt" + text,
			"python3 - a.csv $x <<'EOF' | tee out.txt" + text,
			"python3 -u <<'EOF' | tee out.txt" + text,
			"curl -s -d @- http://h/x <<'EOF' | tee out.json" + text,
			"cat <<'EOF' | psql | tee out.txt" + text,
			"cat <<'EOF' | psql > out.txt" + text,
			"python3 - <<'EOF' | cat > out.txt" + text,
			"(python3 - <<'EOF') | tee out.txt" + text,
			"python3 - \\\n<<'EOF' \\\n| tee out.txt" + text,
		});
		denyAll(test, {
			"cat <<'EOF' | tee f" + text,
			"cat <<'EOF' | sed s/a/b/ | tee f" + text,
			"sed s/a/b/ <<'EOF' | tee f" + text,
			"sort <<'EOF' | tee f" + text,
			"(cat) <<'EOF' | tee f" + text,
			"{ cat; } <<'EOF' | tee f" + text,
			"{ cat <<'EOF' | tee f" + text + "\n}",
			"$c <<'EOF' | tee f" + text,
			"c=cat; $c - <<'EOF' | tee f" + text,
			"bash <<'EOF' | tee f\ncat\nx\nEOF",
			"perl -pe 1 <<'EOF' | tee f" + text,
			"perl -I lib \"-ne\" print <<'EOF' | tee f" + text,
			"python3 -m json.tool <<'EOF' | tee f" + text,
			"python3 tools/copy.py <<'EOF' | tee f" + text,
			"python3 -I tools/copy.py - <<'EOF' | tee f" + text,
			"python3 -c 'import sys; print(sys.stdin.read())' <<'EOF' | tee f" + text,
			"php $run <<'EOF' | tee f" + text,
			"curl -s file:///dev/stdin <<'EOF' | tee f" + text,
			"xargs psql -c <<'EOF' | tee f" + text,
			"cat <<'EOF' | tee f | psql" + text,
			"python3 - <<'A'; cat <<'EOF' | tee f\nx\nA" + text,
			"python3 - <<'A' | cat - <(cat <<'B') | tee f\nx\nA\ny\nB\n",
			"tee f <<'EOF'" + text,
			"tee f <<'EOF' | python3 -" + text,
		}, "here-doc redirect");
	}

	// The slowest took over ten seconds. With all suites running at once, one that is fast takes several times as long.
	void deepCommands(testCase& test) {
		constexpr double MOST_SECONDS = 5;
		const hookChecks checks(test, {builtPrograms::path("ft-hook")});
		const std::vector<std::pair<std::string, std::string>> commands = {
			{"open substitutions", text::repeat("$(a; ", 20000)},
			{"substitutions", text::repeat("$(a; ", 20000) + text::repeat(")", 20000)},
			{"groups", text::repeat("( a; ", 20000)},
			{"backticks", text::repeat("`a \\`", 20000)},
			{"here-docs of a commit",
				"git commit" + text::repeat(" <<'A' x", 10000) + "\n" + text::repeat("A\n", 10000)},
			{"messages of a commit", "git commit" + text::repeat(" -m \"$(cat <<'A'\nx\nA\n)\"", 10000)},
			{"here-docs of ft", "ft write" + text::repeat(" <<'A' x", 10000) + "\n" + text::repeat("A\n", 10000)},
			{"here-docs of ssh", "ssh h" + text::repeat(" <<'A' x", 10000) + "\n" + text::repeat("A\n", 10000)},
			{"variables before a program", text::repeat("a=1 ", 50000) + "git commit <<'A'\nA\n"},
			{"patterns", "ls @" + text::repeat("(a|", 50000)},
			{"subscripts", text::repeat("a[", 50000)},
			{"subscripts behind a long name", "ssh h " + text::repeat("a", 50000) + text::repeat("[1]", 50000)},
			{"conditions", text::repeat("[[ a =~ (b) ]] && ", 20000) + "ls"},
			{"joined lines", "cat <<A\n" + text::repeat("x\\\n", 100000) + "\nA\n"},
		};
		for(const auto& [what, command] : commands) {
			const double begun = wallClock::preciseNow();
			checks.denies("an edit before " + what, FT_GUARD, hookChecks::bash(EDIT + "\n" + command), IN_PLACE);
			checks.answerTo(FT_GUARD, hookChecks::bash(command));
			const double taken = wallClock::preciseNow() - begun;
			test.check(what + ", at once", taken < MOST_SECONDS, text::format("%.1f seconds", taken));
		}
	}

	const testGroup GROUP("hooks", {{"a # in a pattern", hashesInPatterns},
		{"backslashes in backticks", backslashesInBackticks}, {"quotes in ${...}", quotesInBraces},
		{"what is the message of a commit", messagesOfACommitAlone}, {"where a here-doc ends", endsOfHereDocs},
		{"parts nobody read", partsNobodyRead}, {"words that open a case", wordsThatOpenACase},
		{"names in quotes", namesInQuotes}, {"options with long names", optionsWithLongNames},
		{"escapes in a text for a shell", escapesInATextForAShell},
		{"output of a program with a here-doc", outputOfAProgramWithAHereDoc}, {"deep commands", deepCommands}});
}
