// Files that are sound, though the way they are checked could make them look broken.
#include "files.h"
#include "testCase.h"
#include "testEnvironment.h"

namespace {
	const std::string MODULE = "import a from 'a';\nexport default a;\n";
	const std::string BYTE_ORDER_MARK = "\xEF\xBB\xBF";

	struct sample {
		std::string name;
		std::string content;
	};

	// What ft write refuses the content with, '' when it writes it.
	std::string refusal(const testCase& test, const sample& written, programOptions options = {}) {
		options.input = written.content;
		const programAnswer answer = test.ft({"write", "--force", test.pathOf(written.name)}, options);
		if(answer.exit == 0) return "";
		return answer.errors;
	}

	void checkWritten(testCase& test, const std::vector<sample>& samples, const programOptions& options = {}) {
		for(const sample& sound : samples) {
			const std::string said = refusal(test, sound, options);
			test.check(sound.name + " is written: " + sound.content, said.empty(), said);
		}
	}

	void checkRefused(testCase& test, const std::vector<sample>& samples, const std::string& words,
		const programOptions& options = {}) {
		for(const sample& broken : samples) {
			const std::string said = refusal(test, broken, options);
			test.check(broken.name + " is refused: " + broken.content, text::contains(said, words), said);
		}
	}

	void scriptsWithoutExtension(testCase& test) {
		const std::string shebang = "#!/usr/bin/env node\n";
		checkWritten(test, {{"cli", shebang + "const a = 1;\n"}, {"moduleCli", shebang + MODULE}});
		checkRefused(test, {{"cli", shebang + "const a = ;\n"}}, "SyntaxError: Unexpected token ';'");
	}

	void capitalExtensions(testCase& test) {
		checkWritten(test, {{"a.JS", "const a = 1;\n"}, {"a.MJS", MODULE}, {"a.CJS", "const a = 1;\n"}});
		checkRefused(test, {{"a.JS", "const a = ;\n"}}, "SyntaxError: Unexpected token ';'");
	}

	// node takes a script's kind from the nearest package.json, and the copy it reads is among the temporary files.
	void packagesAboveTheCopy(testCase& test) {
		for(const std::string kind : {"commonjs", "module"}) {
			const std::string package = test.newFolder();
			const std::string temporary = package + "/temporary";
			test.write(package + "/package.json", "{\"type\": \"" + kind + "\"}\n");
			test.check("the temporary folder is made", files::makeFolder(temporary), files::lastProblem());
			const programOptions options = {.environment = testEnvironment::with({{"TMPDIR", temporary}})};
			checkWritten(test, {{"esm.js", MODULE}, {"cli", "#!/usr/bin/env node\n" + MODULE},
				{"common.js", "with(Math) max(1, 2);\n"}, {"a.php", "<?php\n"}}, options);
			checkRefused(test, {{"esm.js", "import a from ;\n"}}, "SyntaxError", options);
			test.same("nothing is left in the temporary folder of a " + kind + " package",
				files::names(temporary).value_or(Strings{"no folder"}), Strings{});
		}
	}

	void grammaticalJson(testCase& test) {
		checkWritten(test, {{"marked.json", BYTE_ORDER_MARK + "{\"a\": 1}\n"},
			{"big.json", "{\"a\": 1, \"limit\": -1e400}\n"},
			{"big.jsonc", "{\"limit\": 1e400, // most\n}\n"},
			{"half.json", R"({"high": "\ud800", "low": "\uDFFF", "pair": "\ud83d\ude00", "text": "\\ud800"})"}});
		checkRefused(test, {{"marked.json", BYTE_ORDER_MARK + "{\"a\": }\n"},
			{"twice.json", BYTE_ORDER_MARK + BYTE_ORDER_MARK + "{}\n"}, {"big.json", "{\"a\": 1e400, \"b\": tru}\n"},
			{"big.json", "{\"a\": 1e}\n"}, {"half.json", R"({"a": "\ud8"})"},
			{"half.json", R"({"a": "\ud800", "b": })"}}, "invalid JSON");
	}

	void editsBesideThem(testCase& test) {
		const std::string content = BYTE_ORDER_MARK + "{\"limit\": 1e400, \"port\": 80}\n";
		test.write("settings.json", content);
		const programAnswer edited = test.ft({"replace", "80", "81", test.pathOf("settings.json")});
		test.check("a key beside them is edited", edited.exit == 0, edited.errors);
		test.same("and the rest stays", test.read("settings.json"), text::replace("80", "81", content));
	}

	const testGroup GROUP("formats", {{"scripts without an extension", scriptsWithoutExtension},
		{"extensions in capitals", capitalExtensions},
		{"a package.json above the temporary files", packagesAboveTheCopy},
		{"JSON by its grammar", grammaticalJson}, {"edits beside a mark and a big number", editsBesideThem}});
}
