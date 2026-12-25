// Whether a write of a file that would not parse is refused, and how the program that checks it is run.
#include "files.h"
#include "process.h"
#include "regex.h"
#include "testCase.h"
#include "testEnvironment.h"

namespace {
	struct checkedFormat {
		std::string name;
		std::string sound;
		std::string broken;
		// What a refusal of the broken content says.
		std::string words;
	};

	const std::vector<checkedFormat> CHECKED = {
		{"a.sh", "a() {\n\techo 1\n}\n", "a() {\n\techo 1\n", "invalid shell script"},
		{"a.toml", "[a]\nb = 1\n", "[a]\nb = \n", "invalid TOML"},
		{"a.xml", "<a><b/></a>\n", "<a><b></a>\n", "invalid XML"},
		{"a.svg", "<svg id=\"a\"/>\n", "<svg id=\"a\">\n", "invalid XML"},
		{"a.cjs", "const a = 1;\n", "const a = ;\n", "SyntaxError"},
		{"a.pyi", "def a() -> int: ...\n", "def a( -> int: ...\n", "invalid Python"},
		{"a.json", "{\"a\": 1}\n", "{\"a\": }\n", "invalid JSON"},
		{"b.json", "{\"a\": 1}\n", "{\"a\": 1,}\n", "invalid JSON"},
		{"tsconfig.base.json", "\xEF\xBB\xBF{\n\t// It's \"strict\"\n\t\"a\": [\"//,]\", 1, /* , */],\n}\n", "{\"a\": [,]}\n",
			"invalid JSON"},
		{"c.jsonc", "{\"a\\\"\": 1, // one\n}", "{\"a\": 1 /* }\n", "invalid JSON"},
		{"bom.py", "\xEF\xBB\xBFx = 1\n", "\xEF\xBB\xBFx = \n", "invalid Python"},
		{"latin.py", "# -*- coding: latin-1 -*-\nname = \"caf\xE9\"\n", "def f(a, a):\n    pass\n", "invalid Python"},
		{"late.py", "x = \"\\d\" is 1\n", "def f():\n    pass\nreturn 2\n",
			"invalid Python: SyntaxError: 'return' outside function (line 3)"},
		{"jsx.js", "export default function App() {\n\treturn <div>hi</div>;\n}\n",
			"const a = 1;\n<<<<<<< HEAD\nconst b = <i/>;\n", "SyntaxError"},
		{"tool", "#!/bin/bash\nif true; then\n\t:\nfi\n", "#!/bin/bash\nif true; then\n\t:\n", "invalid shell script"},
	};

	const std::vector<std::pair<std::string, std::string>> UNCHECKED = {
		{"b.sh", "#!/usr/bin/env zsh\nfor a (1 2) echo $a\n"},
		{"c.sh", "#!/bin/bash\nshopt -s extglob\nls !(a)\n"},
		{"b.ts", "const a: = ;\n"},
		{"b.yaml", "a: [\n"},
		{"b.tf", "a {\n"},
		{"old", "#!/usr/bin/python2\nprint 1\n"},
		{"b.xml", "<?xml version=\"1.0\" encoding=\"x-unknown\"?>\n<a/>\n"},
		{"c.xml", "<?xml version=\"1.0\" encoding=\"GB2312\"?>\n<a/>\n"},
		{"fragment.js", "const a = (x) => <>{x}</>;\n"},
		{".zshrc", "for f (~/.zsh/*.zsh) source $f\n"},
		{"c.zsh", "if [[ -n $x ]] { print yes }\n"},
		{"c.ksh", "typeset -A a=([b]=c)\n"},
	};

	// What ft write refuses the content with, '' when it writes it.
	std::string refusal(const testCase& test, const std::string& name, const std::string& content,
		programOptions options = {}) {
		options.input = content;
		const programAnswer written = test.ft({"write", "--force", test.pathOf(name)}, options);
		if(written.exit == 0) return "";
		return written.errors;
	}

	void refusals(testCase& test) {
		for(const checkedFormat& format : CHECKED) {
			const std::string soundRefusal = refusal(test, format.name, format.sound);
			test.check(format.name + ": sound content is written", soundRefusal.empty(), soundRefusal);
			const std::string brokenRefusal = refusal(test, format.name, format.broken);
			test.check(format.name + ": content that does not parse is refused", text::contains(brokenRefusal, format.words),
				brokenRefusal);
		}
	}

	void uncheckedFormats(testCase& test) {
		for(const auto& [name, content] : UNCHECKED) {
			const std::string said = refusal(test, name, content);
			test.check(name + ": nothing here can check it, so it is written", said.empty(), said);
		}
	}

	// A php of the test's own stands in for the checker and writes down the mode of the file it is handed.
	void privateCopy(testCase& test) {
		const std::string standIn = test.newFolder();
		test.write(standIn + "/php", "#!/bin/sh\nfor last; do :; done\nstat -c '%a %n' \"$last\" > '" + standIn + "/seen'\n",
			0755);
		const std::string path = standIn + ":" + process::environmentValue("PATH");
		const std::string said = refusal(test, "secret.php", "<?php\n$password = 'x';\n",
			{.environment = testEnvironment::with({{"PATH", path}})});
		const std::string seen = test.read(standIn + "/seen");
		test.check("the copy a checker reads is private and keeps the extension",
			said.empty() && regex::matches("~^600 .*\\.php$~", seen), said + seen);
		test.check("the copy is removed after the check", !seen.empty() && !files::exists(text::trim(text::part(seen, 4))),
			seen);
	}

	// python3 -c looks for modules in the working folder first, so an ast.py in a project would run at the next write of
	// any Python file.
	void plantedModules(testCase& test) {
		const std::string planted = test.newFolder();
		for(const std::string module : {"ast.py", "tomllib.py", "xml/__init__.py"}) {
			test.write(planted + "/" + module, "print('planted ran')\nraise SystemExit(1)\n");
		}
		const std::vector<std::pair<std::string, std::string>> written = {
			{"a.py", "a = 1\n"}, {"a.toml", "a = 1\n"}, {"a.xml", "<a/>\n"}};
		for(const auto& [name, content] : written) {
			const std::string said = refusal(test, name, content, {.folder = planted});
			test.check(name + ": its check runs no module of the working folder", said.empty(), said);
		}
	}

	const testGroup GROUP("formats", {{"refusals of broken files", refusals}, {"formats nothing checks", uncheckedFormats},
		{"the copy a checker reads", privateCopy}, {"modules in the working folder", plantedModules}});
}
