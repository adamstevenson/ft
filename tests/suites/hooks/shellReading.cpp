// ft-hook: how the two guards read a command line, so that an edit is found however it is spelled and a text that only
// looks like one passes.
#include "hookChecks.h"

namespace {
	const Strings FT_GUARD = {"ftGuard"};
	const Strings SEARCH_GUARD = {"searchGuard"};
	const std::string EDIT = "in-place file editing";
	const std::string REDIRECT = "here-doc redirect";

	hookChecks started(testCase& test) {
		return hookChecks(test, {builtPrograms::path("ft-hook")});
	}

	void denyAll(testCase& test, const Strings& commands, const std::string& words) {
		const hookChecks checks = started(test);
		for(const std::string& command : commands) {
			checks.denies("denied: " + command, FT_GUARD, hookChecks::bash(command), words);
		}
	}

	void allowAll(testCase& test, const Strings& commands) {
		const hookChecks checks = started(test);
		for(const std::string& command : commands) {
			checks.isQuiet("allowed: " + command, FT_GUARD, hookChecks::bash(command));
		}
	}

	void hereDocsBesideSsh(testCase& test) {
		denyAll(test, {
			"ssh h uptime; echo $((1 << n))\nsed -i s/a/b/ f",
			"ssh h uptime; ((x = (1 + 2) << n))\nsed -i s/a/b/ f",
			"ssh h bash <<'A-B'\nls\nA-B\nsed -i s/a/b/ f",
			"ssh h bash <<A\\ B\nls\nA B\nsed -i s/a/b/ f",
			"ssh h ls; echo 'a << b'\nsed -i s/a/b/ f",
			"ssh h ls; echo \"a << b\"\nsed -i s/a/b/ f",
			"ssh h ls; let x=1<<n\nsed -i s/a/b/ f",
			"ssh h bash <<EOF\nls\n\tEOF\nls\nEOF\nsed -i s/a/b/ f",
		}, EDIT);
		allowAll(test, {
			"ssh h bash <<'A-B'\nsed -i s/a/b/ f\nA-B\nls",
			"ssh h bash <<\"A B\"\nsed -i s/a/b/ f\nA B",
			"ssh h bash <<A; ssh g bash <<'B'\nsed -i x f\nA\nsed -i x f\nB\nls",
			"jq -n '{\n \"a\": 1\n}' | ssh h bash -s <<'EOF'\nsed -i s/a/b/ f\nEOF",
			"X='a\nb'; ssh h bash <<'EOF'\nsed -i x f\nEOF",
			"# don't stop\nssh h bash <<'EOF'\nsed -i x f\nEOF",
		});
	}

	void waysToCallSsh(testCase& test) {
		allowAll(test, {
			"timeout 30 ssh host \"sed -i s/a/b/ /etc/motd\"",
			"timeout -k 5 30s ssh host 'sed -i s/a/b/ f'",
			"SSH_AUTH_SOCK=/tmp/a ssh host \"sed -i s/a/b/ f\"",
			"A=\"b c\" D=$(cat d) ssh host 'sed -i s/a/b/ f'",
			"/usr/bin/ssh host 'sed -i s/a/b/ f'",
			"sudo ssh host 'sed -i s/a/b/ f'",
			"sudo -n -u deploy ssh host 'sed -i s/a/b/ f'",
			"nohup ssh host 'sed -i s/a/b/ f'",
			"env A=b ssh host 'sed -i s/a/b/ f'",
			"sshpass -e ssh host 'sed -i s/a/b/ f'",
			"sshpass -p 'x y' ssh host 'sed -i s/a/b/ f'",
			"echo a b | xargs -I{} ssh {} \"sed -i s/a/b/ f\"",
			"timeout 30 ssh host bash <<'EOF'\ncat > out.txt <<'X'\nx\nX\nEOF",
		});
		denyAll(test, {
			"timeout 30 ssh host ls; sed -i s/a/b/ f",
			"A=$(sed -i s/a/b/ f) ssh host ls",
			"sudo sed -i s/a/b/ /etc/ssh/ssh_config",
			"sudo sed -i s/a/b/ ssh",
			"xargs -I{} sed -i s/a/b/ {} ssh",
			"rsync -e ssh a h:b && sed -i s/a/b/ f",
		}, EDIT);
	}

	void substitutionsAmongArguments(testCase& test) {
		allowAll(test, {
			"sed -n 1,20p $(find . -iname readme.md)",
			"sed 's/a/b/' $(grep -l -i foo *.txt)",
			"sed 's/a/b/' $(grep -l -i ')' $(ls -i))",
			"sed 's/a/b/' <(grep -i x f)",
			"sed 's/a/b/' `grep -l -i foo *.txt`",
			"grep $(sed -n 1p f) -i foo g",
			"grep `sed -n 1p f` -i foo `ls`",
		});
		denyAll(test, {
			"sed s/a/b/ $(echo x) -i f",
			"sed s/a/b/ `echo x` -i f",
			"sed -n 1p $(sed -i s/a/b/ f)",
			"sed 's/a/b/' <(echo x) -i f",
			"x=$(sed -i s/a/b/ f)",
			"x=`sed -i s/a/b/ f`",
		}, EDIT);
	}

	void spellingsOfTheOption(testCase& test) {
		denyAll(test, {
			"sed \"-i\" s/a/b/ f",
			"sed -e s/a/b/ \"-i.bak\" f",
			"sed '--in-place' s/a/b/ f",
			"perl \"-pi\" -e s/a/b/ f",
			"perl \"-w\" '-pi' -e s/a/b/ f",
			"perl \"-e\" s/a/b/ -pi f",
			"gawk '-i' inplace '{print}' f",
			"sed $'s/a/it\\'s/' -i f",
			"sed -e 's/a/b/' 2>&1 -i f",
		}, EDIT);
		allowAll(test, {
			"sed s/a/b/ f & ls -i",
			"cat f | sed 's/x/y/' # -i is not used",
			"perl \"script.pl\" -width 3",
		});
	}

	void messagesAndWhatFollows(testCase& test) {
		const std::string message = "\nStop using sed -i in the build\nEOF";
		allowAll(test, {
			"git commit -F - <<'EOF' && git push" + message,
			"git commit -F - <<'EOF' 2>&1 | tail -3" + message,
			"git commit -F - <<'EOF' | tee commit.log" + message,
			"git commit -F - <<'EOF'; git status \"a b\"" + message,
			"git commit -F - <<'EOF' && ssh h 'sed -i s/a/b/ f'" + message + "\nls",
			"# commit it, don't push\ngit commit -F - <<'EOF'" + message,
			"(cd /p && git commit -F - <<'EOF'" + message + "\n)",
			"(git commit -F - <<'EOF'" + message + "\n)",
			"git commit -F - <<'END-MSG'\nStop using sed -i\nEND-MSG",
			"git commit -F - <<'END MSG'\nStop using sed -i\nEND MSG",
		});
		denyAll(test, {
			"git commit -F - <<'EOF' && sed -i s/a/b/ f\nx\nEOF",
			"git commit -F - <<'EOF' && ssh h ls\nx\nEOF\nsed -i s/a/b/ f",
			"git commit -F - <<'EOF' && bash <<'X'\nx\nEOF\nsed -i s/a/b/ f\nX",
			"git commit -F - <<'EOF' && echo $(\nsed -i s/a/b/ f\nEOF\n)",
			"git commit -F - <<'EOF' && echo \\\nx\nEOF\nsed -i s/a/b/ f\nEOF",
			"git commit -F - <<'EOF' && echo 'a\nEOF\nsed -i s/a/b/ f\nEOF\n'",
			"git commit -F - <<'EOF'X\nx\nEOF\nsed -i s/a/b/ f\nEOFX",
			"bash # x\n# git commit -F - <<'EOF'\nsed -i s/a/b/ f\nEOF",
		}, EDIT);
	}

	void payloadsAndWhatFollows(testCase& test) {
		allowAll(test, {
			"cd /p && FT_CLI=1 ft write tool.sh <<'EOF'\nsed -i s/a/b/ \"$1\"\nEOF",
			"FT_CLI=1 ft write tool.sh <<'EOF' && chmod +x tool.sh\nsed -i s/a/b/ \"$1\"\nEOF",
			"FT_CLI=1 ft write tool.sh <<'EOF'\nsed -i s/a/b/ \"$1\"\nEOF\nls",
			"FT_CLI=1 ft write \"a tool.sh\" <<'EOF'\ncat > out.txt <<'X'\nx\nX\nEOF",
			"FT_CLI=1 ft write a.sh <<'EOF'\nsed -i x f\nEOF\ngit commit -F - <<'EOF'\nsed -i\nEOF",
		});
		denyAll(test, {
			"FT_CLI=1 ft write a.sh <<'EOF' && sed -i s/a/b/ f\nx\nEOF",
			"cd /p && FT_CLI=1 ft write a.sh <<'EOF'\nx\nEOF\nsed -i s/a/b/ f",
			"FT_CLI=1 ft write a.sh && bash <<'EOF'\nsed -i s/a/b/ f\nEOF",
			"FT_CLI=1 ft write a.sh # <<'EOF'\nsed -i s/a/b/ f\nEOF",
		}, EDIT);
	}

	void redirectsOfCat(testCase& test) {
		denyAll(test, {
			"cat>f.txt <<EOF\nx\nEOF",
			"cat>>f.txt <<EOF\nx\nEOF",
			"cat <<'EOF' &> f.txt\nx\nEOF",
			"cat <<'EOF' | sed s/x/y/ > f.txt\nx\nEOF",
			"cat <<'EOF' | grep \\\" > \"f.txt\"\nx\nEOF",
			"cat <<'EOF' | sudo sh -c 'cat > /etc/motd'\nx\nEOF",
			"bash -c \"cat > f.txt <<EOF\nx\nEOF\"",
		}, REDIRECT);
		allowAll(test, {
			"cat <<EOF | awk '$2 > 10'\na 5\nEOF",
			"cat <<'EOF' | mail -s \"size > limit\" me\nx\nEOF",
			"cat <<'EOF' | grep \"a \\\" > b\"\nx\nEOF",
			"cat <<'EOF' &> /dev/null\nx\nEOF",
		});
	}

	void codeForPython(testCase& test) {
		denyAll(test, {
			"python3 -c \"open(str(p()), 'w').write('x')\"",
			"python3 - <<'EOF'\nopen(os.path.join(os.path.dirname(__file__), 'f'), 'w')\nEOF",
			"python3 -c \"open(')', 'w')\"",
			"python3 -uc \"open('f','w').write('x')\"",
			"python3 -Ic \"open('f','w').write('x')\"",
			"python3 -Bc \"open('f','w').write('x')\"",
			"python2 -c \"open('f','w').write('x')\"",
			"python3.11 -c \"open('f','w').write('x')\"",
			"python3 -c\"open('f','w').write('x')\"",
			"python3 - 2>&1 <<'EOF'\nopen('f','w')\nEOF",
			"python3 - <<'A-B'\nprint(1)\nopen('f','w')\nA-B",
			"python3 <<< \"open('f','w')\"",
			"python3 -c \"print('a << b'); open('f','w')\"",
			"python3 -c \"$(cat <<'EOF'\nprint(\"it's\")\nimport os; os.remove(\"f\")\nEOF\n)\"",
			"bash -c \"python3 -c \\\"import os; os.remove('f')\\\"\"",
			"python3 -c 'print(1)'; python3 -c 'import os; os.remove(\"f\")'",
			"python3 -c \"import fileinput; [print(l) for l in fileinput.input('f', inplace=True)]\"",
			"python3 -c \"import shutil; shutil.move('a', 'b')\"",
			"python3 -c \"from pathlib import Path; Path('a').rename('b')\"",
			"python3 -c \"from pathlib import Path; Path('a').unlink()\"",
			"S=\"open('f','w').write('x')\"; python3 -c \"$S\"",
			"python3 - <<'A'; python3 - <<'B'\nprint(1)\nA\nopen('f','w')\nB",
			"python3 - <<'EOF'\nrg = open('f', 'w')\nEOF",
		}, EDIT);
		allowAll(test, {
			"python3 -c \"open(a(b(c)), 'r')\"",
			"python3 -c \"print(open('f').read(), 'w')\"",
			"python3 -m cProfile a.py; echo \"open('f','w')\"",
			"python3 -c \"d.drop('x', axis=1, inplace=True)\"",
			"python3 -c \"d.rename(columns={'a': 'b'})\"",
			"python3 -c \"print(1)\"; grep -n os.remove src",
			"python3 -c \"print(1)\" > a; git log -S os.rename",
			"python3 - <<'EOF'\nprint(1)\nEOF\ngrep -n os.remove src",
			"python3 -c 'import subprocess; subprocess.run([\"ls\"], stderr=open(\"/dev/null\", \"w\"))'",
		});
	}

	void searchesForTheWords(testCase& test) {
		allowAll(test, {
			"grep -rn 'sed -i' docs",
			"grep sed -i f",
			"cd /p && /usr/bin/grep sed -i f",
			"git log --grep='sed -i' --oneline",
			"git -C /p --no-pager grep \"sed -i\" | head",
			"ls | xargs rg 'perl -pi' > found.txt",
		});
		denyAll(test, {
			"grep -l x * | xargs sed -i s/a/b/",
			"grep x $(sed -i s/a/b/ f)",
			"grep x \"$(sed -i s/a/b/ f)\"",
			"grep x f; sed -i s/a/b/ f",
			"grep x f\nsed -i s/a/b/ f",
			"bash -c \"cd p; grep x f\" && sed -i \"s/a/b/\" f",
			"bash -c \"cd $(pwd); grep x f\" && sed -i \"s/a/b/\" f",
			"grep x <<'EOF' | sed -i s/a/b/ f\nx\nEOF",
			"grep -n foo f  # don't stop\nsed -i 's/a/b/' f",
			"git log -3 # what's new\nsed -i 's/a/b/' f",
		}, EDIT);
	}

	void helpOfTheCommandLine(testCase& test) {
		allowAll(test, {"ft replace --help", "ft setlines --help | head", "ft batch -h"});
		denyAll(test, {"ft replace a b f --help", "ft replace -hx b f", "ls; ft rereplace a b f"},
			"not through the ft command line");
	}

	// PCRE gives up on these, or needs more steps than a hook has time for.
	void longNestings(testCase& test) {
		const hookChecks checks = started(test);
		const std::string edit = "; sed -i s/a/b/ f";
		const std::vector<std::pair<std::string, std::string>> commands = {
			{"open brackets", "sed " + text::repeat("(", 100000) + edit},
			{"open substitutions", "sed " + text::repeat("$(a ", 10000) + edit},
			{"backticks", "sed " + text::repeat("`a ", 50000) + edit},
			{"wrappers", text::repeat("xargs -a ", 50000) + "x" + edit},
			{"pythons with code", text::repeat("python -c ", 50000) + edit},
			{"nested opens", "python -c '" + text::repeat("open(", 50000) + "'" + edit},
		};
		for(const auto& [what, command] : commands) {
			const Json answer = checks.soonAnswerTo(what, FT_GUARD, hookChecks::bash(command));
			test.check("an edit is found behind " + what, text::contains(answer.plain(), EDIT), answer.plain());
		}
	}

	void enginesOfUgrep(testCase& test) {
		const hookChecks checks = started(test);
		for(const std::string command : {"ugrep -e 'a -P b{0,220}' f", "ugrep -e '--perl-regexp b{0,220}' f",
			"ugrep -e -P 'b{0,220}' f", "ugrep -eF 'b{0,220}' f", "x=`ugrep 'a{0,220}' f`", "\\ugrep 'a{0,220}' f"}) {
			checks.denies("too many states: " + command, SEARCH_GUARD, hookChecks::bash(command), "search-guard");
		}
		for(const std::string command : {"ugrep -F 'x{0,220}' f", "ugrep --fixed-strings 'x{0,220}' f",
			"ugrep -rnF 'x{0,220}' f", "ugrep 'x{0,220}' -P f", "ugrep '-P' 'x{0,220}' f",
			"x=`ugrep a f`; rg 'b{0,220}' `ls`"}) {
			checks.isQuiet("few enough: " + command, SEARCH_GUARD, hookChecks::bash(command));
		}
	}

	const testGroup GROUP("hooks", {{"here-docs beside ssh", hereDocsBesideSsh}, {"ways to call ssh", waysToCallSsh},
		{"substitutions among arguments", substitutionsAmongArguments},
		{"spellings of the option", spellingsOfTheOption},
		{"messages and what follows them", messagesAndWhatFollows},
		{"payloads and what follows them", payloadsAndWhatFollows}, {"redirects of cat", redirectsOfCat},
		{"code for python", codeForPython}, {"searches for the words", searchesForTheWords},
		{"help of the command line", helpOfTheCommandLine}, {"long nestings", longNestings},
		{"engines of ugrep", enginesOfUgrep}});
}
