// ft-hook: input that is no call, and the two guards that refuse a command line: ftGuard for writes that go past ft,
// and searchGuard for patterns that take ugrep's automaton too many states.
#include "files.h"
#include "hookChecks.h"

namespace {
	const Strings FT_GUARD = {"ftGuard"};
	const Strings SEARCH_GUARD = {"searchGuard"};

	hookChecks started(testCase& test) {
		return hookChecks(test, {builtPrograms::path("ft-hook")});
	}

	std::string firstLine(const std::string& text) {
		return text.substr(0, text.find('\n'));
	}

	void inputThatIsNoCall(testCase& test) {
		const hookChecks checks = started(test);
		const std::vector<std::pair<std::string, std::string>> inputs = {{"text", "not json at all"}, {"nothing", ""},
			{"a number", "5"}, {"an empty object", "{}"}};
		for(const std::string name : {"ftGuard", "searchGuard", "reviewGate", "ftNudge", "cleanCodeLint", "cleanCodeNudge",
			"cleanCodeGate"}) {
			for(const auto& [what, input] : inputs) {
				test.same(name + " lets " + what + " pass", checks.answerToText({name}, input), nullptr);
			}
			test.same(name + " says on stderr that it read no call", checks.complaintOnText({name}, "not json at all"),
				name + ": stdin holds no JSON object\n");
			test.same(name + " has nothing to say of an empty one", checks.complaintOnText({name}, "{}"), "");
		}
		const std::string refusal = checks.answerToText({"nothingOfTheKind"}, "[]").text();
		test.check("a name that is no hook is refused with those there are",
			text::startsWith(refusal, "exit 1: usage: ft-hook <ftGuard|searchGuard|"), refusal);
	}

	void editsInPlace(testCase& test) {
		const hookChecks checks = started(test);
		const Strings commands = {
			"sed -i 's/a/b/' file.txt",
			"sed -ri.bak -e 's/a/b/' file.txt",
			"sed --in-place 's/a/b/' file.txt",
			"cd /tmp && sed -i 's/a/b/' file.txt",
			"perl -pi -e 's/a/b/' file.txt",
			"perl -i.bak -ne 'print' file.txt",
			"gawk -i inplace '{print}' file.txt",
			R"~(python3 -c "open('f','w').write('x')")~",
			R"(python -c 'from pathlib import Path; Path("f").write_text("x")')",
			R"(python3 -c 'import os; os.rename("a", "b")')",
			"sed -ie 's/a/b/' f",
			"sed -ibak 's/a/b/' f",
			"sed -i_old 's/a/b/' f",
			"sed 's|a|b|;s/c/d/' -i f",
			"sed -n '/a/{\np\n}' -i f",
			"sed \\\n\t-i 's/a/b/' f",
			"sed 's/a/b/' f |\nxargs sed -i 's/a/b/'",
			"perl -pibak -e 's/a/b/' f",
			"perl -pe 's|a|b|' -i f",
			"perl -I lib -0777 -pi -e 's/a/b/' f",
			R"(python3 -c 'open("f", "r+").write("x")')",
			R"(python3 -c 'open("f", mode="wb")')",
			R"~(python3 -c "open(\"f\", \"a\")")~",
			R"(python3 -c 'open(name("b"), "w")')",
			R"(python3 -c 'Path("f").open("w")')",
			"python3 -c '\nimport os\nos.remove(\"f\")'",
			"python3 - <<'EOF'\nopen('f.txt', 'w').write('x')\nEOF",
			"python3 <<EOF\nopen('f.txt', 'w')\nEOF",
		};
		for(const std::string& command : commands) {
			checks.denies("denied: " + command, FT_GUARD, hookChecks::bash(command), "in-place file editing");
		}
	}

	void harmlessCommands(testCase& test) {
		const hookChecks checks = started(test);
		const Strings commands = {
			"sed -n '1,5p' file.txt",
			"echo x | sed 's/a/b/'",
			"echo x | sed --expression='s/a/b/'",
			"perl -e 'print 42'",
			"perl -I lib script.pl",
			"awk '{print $1}' file.txt",
			"python3 build.py",
			R"(python3 -c 'print(open("f").read())')",
			"echo needle | grep -i needle",
			"ssh build.example.org \"sed -i 's/a/b/' /etc/motd\"",
			"cd /srv && ssh -p 22 host ft batch /remote/f",
			"ft show src/app.php 10 40",
			"ft grep -F needle src/app.php && ft outline src/app.php",
			"ft help batch",
			"shift left; craft beer",
			"psql <<'EOF' > out.json",
			"mysql <<'EOF'",
			"cat file.txt",
			"echo hi > out.log",
			"make 2>&1 | tee build.log",
			"psql <<'EOF' > out.json\nSELECT 1\nEOF",
			"printf 'a' > t.txt\n/home/u/ft batch --no-diff t.txt <<'EOF'\nx\nEOF",
			"sed -n '1,5p' a.txt\ngrep -i needle b.txt",
			"sed -n '1,5p' a.txt\nls -i b.txt",
			"perl -ne 'print' a.txt\ngrep -i x b.txt",
			"man sed\ngrep -i x y",
			"gawk '{print}' a\nfoo -i inplace",
			"sed -n '/ -width/p' f",
			"sed -n -fmain.sed f",
			"perl script.pl -width 3",
			R"(python3 -c 'print(open("access.log").read())')",
			R"(python3 -c 'print(open("words.txt", encoding="ascii").read())')",
			R"(python3 -c 'import json; json.load(open("app.json", "rb"))')",
			"python3 - <<'EOF'\nprint(open('words.txt').read())\nEOF",
			"python3 build.py\nmysql <<'EOF'\nopen('f', 'w')\nEOF",
			"cat <<'EOF' > /dev/null",
			"cat <<'EOF' 2>&1",
			"cat <<'EOF' | tee \"/dev/stderr\"",
		};
		for(const std::string& command : commands) {
			checks.isQuiet("allowed: " + command, FT_GUARD, hookChecks::bash(command));
		}
		checks.isQuiet("another tool is none of its business", FT_GUARD,
			Json::object({{"tool_name", "Write"}, {"tool_input", Json::object({{"command", "sed -i x f"}})}}));
	}

	void longCommands(testCase& test) {
		const hookChecks checks = started(test);
		const std::string edit = "; sed -i s/a/b/ f";
		const std::vector<std::pair<std::string, std::string>> commands = {
			{"many seds", "echo " + text::repeat("sed ", 100000) + edit},
			{"many quoted seds", text::repeat("sed 'a' ", 60000) + edit},
			{"many perls", text::repeat("perl -x ", 60000) + edit},
			{"many pythons", text::repeat("python ", 100000) + edit},
			{"many tees", "cat <<A " + text::repeat("-tee ", 100000) + edit},
			{"more words than PCRE takes steps", "sed -n p " + text::repeat("fi ", 300000) + edit},
			{"a script too long to be read", "python3 -c 'x=[" + text::repeat("1,", 1000000) + "]; open(\"f\",\"w\")'"}};
		for(const auto& [what, command] : commands) {
			const Json answer = checks.soonAnswerTo(what, FT_GUARD, hookChecks::bash(command));
			test.check("an edit is found behind or in " + what, text::contains(answer.plain(), "in-place file editing"),
				answer.plain());
		}
	}

	// What ssh runs is another machine's, and only that.
	void editsBesideSsh(testCase& test) {
		const hookChecks checks = started(test);
		for(const std::string command : {"sed -i s/a/b/ local.txt; ssh host true", "sed -i s/a/b/ local.txt && ssh host true",
			"ls ; ssh h ls; sed -i x f", "ssh h 'cat a' > a 2>&1; sed -i x f", "ssh h bash <<'EOF'\nls\nEOF\nsed -i x f",
			"ssh h bash <<'EOF' && sed -i x f\nls\nEOF", "v=$(ssh h cat v) && sed -i \"s/a/$v/\" f",
			"cat <<< ssh\nssh h ls\nsed -i x f"}) {
			checks.denies("an edit beside a call of ssh: " + command, FT_GUARD, hookChecks::bash(command),
				"in-place file editing");
		}
		for(const std::string command : {"ssh h \"cd /srv\nsed -i 's/a/b/' f\"", "ssh a true; ssh b \"sed -i 's/a/b/' f\"",
			"ssh a true\nssh b \"sed -i 's/a/b/' f\"", "for h in a b; do ssh $h 'sed -i x f'; done",
			"ssh h bash <<'EOF'\nsed -i x f\nEOF", "cat <<'EOF' | ssh h bash\nsed -i x f\nEOF\nls",
			"ssh h 2>&1 bash <<-EOF\n\tsed -i x f\n\tEOF", "ssh h bash <<< 'sed -i x f'",
			"ssh h \"cat > f <<EOF\nx\nEOF\"", "ssh h \\\n\t'sed -i x f'", "out=$(ssh h 'sed -i x f')"}) {
			checks.isQuiet("what ssh itself runs: " + command, FT_GUARD, hookChecks::bash(command));
		}
	}

	void theRelayOfTheSettings(testCase& test) {
		const hookChecks checks = started(test);
		const Json byTilde = hookChecks::bash("~/bin/far \"sed -i 's/a/b/' f\"");
		const Json byPath = hookChecks::bash(checks.homeFolder() + "/bin/far \"sed -i 's/a/b/' f\"");
		checks.denies("a program is no relay until the settings say so", FT_GUARD, byTilde, "ft-guard");
		test.write("home/.config/ft/config.json", R"({"relay":"~/bin/far"})");
		checks.isQuiet("what the relay runs is another machine's", FT_GUARD, byTilde);
		checks.isQuiet("also by its whole path", FT_GUARD, byPath);
		checks.denies("an edit beside it is this one's", FT_GUARD, hookChecks::bash("~/bin/far ls; sed -i 's/a/b/' f"),
			"ft-guard");
		checks.denies("another program is none", FT_GUARD, hookChecks::bash("~/bin/near \"sed -i 's/a/b/' f\""), "ft-guard");
		checks.denies("nor is a path that has ssh in it", FT_GUARD, hookChecks::bash("sed -i 's/a/b/' ~/.ssh/config"),
			"ft-guard");
		test.write("mine.json", R"({"relay":"/opt/near"})");
		checks.isQuiet("FT_CONFIG names other settings", FT_GUARD, hookChecks::bash("/opt/near \"sed -i 's/a/b/' f\""),
			{{"FT_CONFIG", test.pathOf("mine.json")}});
	}

	// What a refusal advises has to be there, so a tool the user turned off is not named.
	void toolsTurnedOff(testCase& test) {
		const hookChecks checks = started(test);
		const Json inPlace = hookChecks::bash("sed -i 's/a/b/' f");
		const Json heredoc = hookChecks::bash("cat > f <<'EOF'");
		const Json commandLine = hookChecks::bash("ft replace a b f");
		const auto refusalOf = [&](const Json& call) { return checks.answerTo(FT_GUARD, call).plain(); };
		test.write("home/.config/ft/config.json", R"({"tools":{"off":["batch"]}})");
		for(const Json& call : {inPlace, heredoc, commandLine}) {
			const std::string refusal = refusalOf(call);
			test.check("a refusal names the tools that are on: " + call.plain(),
				text::contains(refusal, "ft_write") && !text::contains(refusal, "ft_batch"), refusal);
		}
		test.write("home/.config/ft/config.json", R"({"tools":{"off":["edit"]}})");
		for(const Json& call : {inPlace, heredoc}) {
			const std::string refusal = refusalOf(call);
			test.check("with none on it names none: " + call.plain(),
				text::contains(refusal, "file tools of this session") && !text::contains(refusal, "ft_"), refusal);
		}
		checks.isQuiet("and the command line of ft may edit", FT_GUARD, commandLine);
		test.write("home/.config/ft/config.json", R"({"tols":{}})");
		checks.denies("settings that are wrong count as none", FT_GUARD, commandLine, "ONE ft_batch call");
		test.check("which stderr says", text::contains(checks.complaintOn(FT_GUARD, commandLine), "\"tols\""),
			checks.complaintOn(FT_GUARD, commandLine));
	}

	void filesWrittenByTheShell(testCase& test) {
		const hookChecks checks = started(test);
		for(const std::string command : {"ft batch src/app.php <<'EOF'\n@@ft-x@@ replace\nx\n@@ft-x@@\nEOF",
			"ft write --force notes.md", "ft replace old new file.php"}) {
			checks.denies("steered to the MCP tools: " + command, FT_GUARD, hookChecks::bash(command), "ONE ft_batch call");
		}
		checks.isQuiet("FT_CLI=1 is the way in without them", FT_GUARD,
			hookChecks::bash("FT_CLI=1 ft batch src/app.php <<'EOF'\nx\nEOF"));
		const Strings redirects = {
			"cat > out.txt <<'EOF'",
			"cat <<'EOF' > src/Foo.php",
			"tee notes.md <<'EOF'",
			"cat > ~/notes.txt <<'EOF'",
			"cat > \"out.txt\" <<'EOF'",
			"cat >'out.txt' <<'EOF'",
			"cat > $HOME/notes.txt <<'EOF'",
			"cat >> ~/.bashrc <<'EOF'",
			"cat <<'EOF'>out.txt",
			"tee ~/notes.txt <<'EOF'",
			"tee --append \"a b\" <<'EOF'",
			"cat > 2024.txt <<'EOF'",
			"cat <<'EOF' \\\n\t> out.txt",
			"bash <<'EOF'\ncat > out.txt <<'X'\nhi\nX\nEOF",
		};
		for(const std::string& command : redirects) {
			checks.denies("no file by here-doc: " + command, FT_GUARD, hookChecks::bash(command), "here-doc redirect");
		}
	}

	void payloadsOfALoneCall(testCase& test) {
		const hookChecks checks = started(test);
		const Strings payloads = {
			"FT_CLI=1 ft batch a.sh <<'P'\nsed -i 's/a/b/' conf\nP",
			"FT_CLI=1 " + builtPrograms::path("ft") + " batch a.sh <<'P'\nsed -i 's/a/b/' conf\nP",
			"FT_CLI=1 ft batch a.sh <<-'P'\nsed -i 's/a/b/' conf\n\tP",
			"FT_CLI=1 ft batch a.sh << 'P'\nsed -i 's/a/b/' conf\nP",
			"FT_CLI=1 ft batch a.sh <<\"P\"\nsed -i 's/a/b/' conf\nP",
			"FT_CLI=1 ft write tools/build.sh <<'P'\n#!/bin/sh\ncat > out.txt <<'EOF'\nhi\nEOF\nP\n",
		};
		for(const std::string& command : payloads) {
			checks.isQuiet("a payload is no shell: " + firstLine(command), FT_GUARD, hookChecks::bash(command));
		}
	}

	// Bash runs these here and hands ssh what they print.
	void substitutionsForSsh(testCase& test) {
		const hookChecks checks = started(test);
		for(const std::string command : {"ssh h \"$(sed -i 's/a/b/' f)\"", "ssh h $(sed -i s/a/b/ f)",
			"ssh h `sed -i s/a/b/ f`", "ssh h \"`sed -i s/a/b/ f`\"", "ssh h bash <(sed -i s/a/b/ f)",
			"ssh h ls > >(sed -i s/a/b/ f)", "ssh h \"${x:-$(sed -i s/a/b/ f)}\"", "ssh h cat <<< \"$(sed -i s/a/b/ f)\"",
			"ssh h bash <<EOF\nls $(sed -i s/a/b/ f)\nEOF", "ssh h bash <<EOF\n`sed -i s/a/b/ f`\nEOF\nls",
			"ssh h bash <<EOF\n$(\nsed -i s/a/b/ f\n)\nEOF"}) {
			checks.denies("run here for ssh: " + command, FT_GUARD, hookChecks::bash(command), "ft-guard");
		}
		for(const std::string command : {"ssh h '$(sed -i s/a/b/ f)'", "ssh h \"\\$(sed -i s/a/b/ f)\"",
			"ssh h \"sed -i s/$a/${b}/ f\"", "ssh $HOST 'sed -i x f'", "ssh h bash <<'EOF'\n$(sed -i s/a/b/ f)\nEOF",
			"ssh h bash <<EOF\nsed -i s/$a/b/ f\nEOF", "ssh h bash <<EOF\n\\$(sed -i s/a/b/ f)\nEOF"}) {
			checks.isQuiet("run there by ssh: " + command, FT_GUARD, hookChecks::bash(command));
		}
	}

	// The message of a commit is text for git, whatever it tells of.
	void messagesOfCommits(testCase& test) {
		const hookChecks checks = started(test);
		const std::string message = "\n- ft write --force refuses it\n- sed -i x f is gone\ncat > a.txt <<'X'\nEOF";
		const Strings commits = {
			"git commit -F - <<'EOF'" + message,
			"git commit -q -F - -- src \"a b\" <<'EOF'" + message + "\ngit status",
			"git -C /p commit --file=- <<\"EOF\"" + message,
			"git commit -qF - <<-'EOF'\n\tft write a\n\tEOF\nls",
			"cd /p; git diff | grep -vE '^(a|b)/' && git commit -F - <<'EOF'" + message,
			"git commit -F - -- a <<'EOF'" + message + "\ngit commit -F - -- b <<'EOF'" + message + "\ngit log -1",
		};
		for(const std::string& command : commits) {
			checks.isQuiet("a message is no shell: " + firstLine(command), FT_GUARD, hookChecks::bash(command));
		}
	}

	void editsBesideCommits(testCase& test) {
		const hookChecks checks = started(test);
		const std::string edit = "\nsed -i 's/a/b/' f\nEOF";
		const std::vector<std::pair<std::string, std::string>> commands = {
			{"after the message", "git commit -F - <<'EOF'\nx\nEOF\nsed -i 's/a/b/' f"},
			{"before the commit", "sed -i 's/a/b/' f; git commit -F - <<'EOF'\nx\nEOF"},
			{"after a line that a backslash seems to join to the end",
				"git commit -F - <<'EOF'\nx \\\nEOF\nsed -i 's/a/b/' f\nEOF"},
			{"in a message the shell expands", "git commit -F - <<EOF\n$(sed -i 's/a/b/' f)\nEOF"},
			{"in a here-doc for another program", "git commit -F m.txt; bash <<'EOF'" + edit},
			{"in one of two here-docs", "bash <<'EOF'; git commit -F - <<'X'" + edit + "\nx\nX"},
			{"with the commit in an argument", "sh -s \"; git commit -F - \" <<'EOF'" + edit},
			{"with the commit in a comment", "bash # git commit -F - <<'EOF'" + edit},
			{"under an alias of git", "git -c alias.x='!sh' x commit -F - <<'EOF'" + edit},
			{"in a commit that reads no message there", "git commit -m x <<'EOF'" + edit},
			{"in a message that never ends", "git commit -F - <<'EOF'\nsed -i 's/a/b/' f"},
		};
		for(const auto& [where, command] : commands) {
			checks.denies("an edit " + where, FT_GUARD, hookChecks::bash(command), "ft-guard");
		}
	}

	void textJudgedAsShell(testCase& test) {
		const hookChecks checks = started(test);
		const std::vector<std::pair<std::string, std::string>> commands = {
			{"another ft", "FT_CLI=1 /tmp/x/ft batch a.sh <<'P'\nsed -i 's/a/b/' conf\nP"},
			{"a command after the payload", "FT_CLI=1 ft batch a.txt <<'EOF'\nx\nEOF\ncat > b.txt <<'EOF'\ny\nEOF"},
			{"a bash here-doc on the same line", "ft show a.php && bash <<'EOF'\nsed -i 's/x/y/' a.php\nEOF"},
			{"ft named in the middle", "echo ft x; bash <<'EOF'\nsed -i 's/x/y/' f\nEOF"},
			{"a quoted <<", "ft grep \"<<A\" f\nsed -i 's/a/b/' somefile"},
			{"ft inside an argument", "sh -s \"; ft x\" <<'EOF'\nsed -i 's/a/b/' f\nEOF"},
			{"an unquoted here-doc", "ft show <<EOF\n$(sed -i 's/x/y/' /path/to/file)\nEOF"},
			{"a comment that hides the opener", "ft show # <<'EOF'\nsed -i 's/x/y/' /some/file\nEOF"},
			{"another assignment", "FOO=1 FT_CLI=1 ft batch a.sh <<'P'\nsed -i 's/a/b/' f\nP"},
			{"a command that reads no stdin", "FT_CLI=1 ft show a.php <<'P'\nsed -i 's/a/b/' f\nP"},
			{"an opener that ends in a CR",
				"FT_CLI=1 ft batch a.txt <<'EOF'\r\npayload\nEOF\r\nsed -i 's/a/b/' target.php\nEOF"},
			{"a terminator with a CR", "FT_CLI=1 ft batch a.sh <<'EOF'\nsed -i 's/a/b/' f\nEOF\r"},
			{"a here-doc that never ends", "FT_CLI=1 ft batch a.txt <<'EOF'\nsed -i 's/a/b/' f"},
		};
		for(const auto& [what, command] : commands) {
			checks.denies("judged as shell: " + what, FT_GUARD, hookChecks::bash(command), "ft-guard");
		}
	}

	void theFtBesideTheHook(testCase& test) {
		test.makeFolder("moved");
		const std::string moved = test.pathOf("moved");
		const bool isCopied = files::copy(builtPrograms::path("ft-hook"), moved + "/ft-hook")
			&& files::setMode(moved + "/ft-hook", 0755);
		if(!isCopied) test.stop("cannot copy ft-hook: " + files::lastProblem());
		const hookChecks relocated(test, {moved + "/ft-hook"});
		const std::string payload = " batch a.sh <<'P'\nsed -i 's/a/b/' conf\nP";
		relocated.isQuiet("a copy trusts the ft beside it", FT_GUARD,
			hookChecks::bash("FT_CLI=1 " + moved + "/ft" + payload));
		relocated.denies("and no other", FT_GUARD,
			hookChecks::bash("FT_CLI=1 " + builtPrograms::path("ft") + payload), "ft-guard");
	}

	void searches(testCase& test) {
		const hookChecks checks = started(test);
		const Strings costly = {
			R"(ugrep -G -o curl[^"\]\{0,220\}example[^"\]\{0,220\} /tmp/session.jsonl)",
			"ugrep -E 'x{0,100}y' file.txt",
			R"(ug -o 'a\{300\}b' file.txt)",
			"ugrep 'a{0,20}b{0,20}c' file.txt",
			"ugrep 'a{0,32}b' file.txt",
			"cd /tmp && ugrep -o 'x{0,220}' log.jsonl",
			"ugrep 'x{0,99999999999999999999}' f",
			"cp -P a b; ug 'a{0,220}' .",
			"xargs ug 'a{0,220}'",
			"(/usr/bin/ugrep 'a{0,220}' .)",
			"ug \\\n\t'a{0,220}' .",
			"bash -c \"ug 'a{0,220}' .\"",
		};
		for(const std::string& command : costly) {
			checks.denies("too many states: " + command, SEARCH_GUARD, hookChecks::bash(command), "search-guard");
		}
		const Strings cheap = {
			R"(ugrep -P -o curl[^"\]{0,220}example /tmp/s.jsonl)",
			"ugrep -oP 'x{0,220}' file.txt",
			"ugrep --perl-regexp 'x{0,220}' file.txt",
			"ugrep -o 'curl.*example' file.txt",
			"ugrep 'a{0,31}b' file.txt",
			R"(ugrep 'a\{100,\}b' file.txt)",
			R"(grep -o 'x\{0,220\}' file.txt)",
			"rg -o 'x{0,220}' file.txt",
			"ugrep -c foo file.txt | awk '{print $1}'",
			"./debug 'x{0,220}' file.txt",
			"ug 'x' . ; echo '{1,99}'",
			"ls /ug/x{1,40}",
			"rg 'ug{0,99}'",
		};
		for(const std::string& command : cheap) {
			checks.isQuiet("few enough: " + command, SEARCH_GUARD, hookChecks::bash(command));
		}
	}

	const testGroup GROUP("hooks", {{"input that is no call", inputThatIsNoCall}, {"edits in place", editsInPlace},
		{"harmless commands", harmlessCommands}, {"long commands", longCommands},
		{"edits beside ssh", editsBesideSsh}, {"substitutions for ssh", substitutionsForSsh}, {"the relay of the settings", theRelayOfTheSettings},
		{"tools turned off", toolsTurnedOff},
		{"files written by the shell", filesWrittenByTheShell},
		{"payloads of a lone ft call", payloadsOfALoneCall}, {"text judged as shell", textJudgedAsShell},
		{"messages of commits", messagesOfCommits}, {"edits beside commits", editsBesideCommits},
		{"the ft beside the hook", theFtBesideTheHook}, {"searches", searches}});
}
