// The syntax check before a write: PHP by php itself, Python by python3, JSON by ft.
#include "answerWords.h"
#include "batchPayload.h"
#include "files.h"
#include "process.h"
#include "testCase.h"

namespace {
	using namespace answerWords;
	using namespace batchPayload;

	const std::string OK_FUNCTION = "<?php\nfunction ok() {\n\treturn 1;\n}\n";

	// Takes the closing brace of that function away.
	std::string breakingEdit() {
		return replacing("\treturn 1;\n}", "\treturn 1;");
	}

	void phpEdits(testCase& test) {
		if(process::find("php").empty()) return;
		checkRefusal(test, "a syntax break is reported", {.file = "broken.php", .content = OK_FUNCTION,
			.payload = breakingEdit(), .exit = 1, .words = "parse"});
		test.check("the broken edit is still applied, not silently reverted",
			text::contains(test.read("broken.php"), "return 1;"));
		checkRefusal(test, "J: an edit that would break syntax is refused", {.file = "j1.php", .content = OK_FUNCTION,
			.payload = breakingEdit(), .exit = 1, .words = "parse"});
		test.same("J: the file is left intact", test.read("j1.php"), OK_FUNCTION);
		checkRefusal(test, "batch refuses a result that would not parse", {.file = "inv.php", .content = OK_FUNCTION,
			.payload = breakingEdit(), .exit = 1, .words = "parse"});
		checkRefusal(test, "a batch delete that breaks syntax is reported", {.file = "v.php", .content = OK_FUNCTION,
			.payload = section("delete L4") + END, .exit = 1, .words = "parse"});
		checkEdit(test, "a valid php edit passes validation", {.file = "ok.php", .before = "<?php\n$a = 1;\n",
			.payload = replacing("$a = 1;", "$a = 2;"), .after = "<?php\n$a = 2;\n"});
	}

	void allowedInvalid(testCase& test) {
		test.write("j1.php", OK_FUNCTION);
		const programAnswer allowed = test.ft({"batch", "--allow-invalid", "j1.php"}, {.input = breakingEdit()});
		test.check("J: --allow-invalid still permits it", allowed.exit == 0, allowed.all());
		test.write("inv.php", OK_FUNCTION);
		const programAnswer again = test.ft({"batch", "--allow-invalid", "inv.php"}, {.input = breakingEdit()});
		// The PHP suite has this label twice: here for batch, and below for write.
		test.check("--allow-invalid writes it anyway", again.exit == 0, again.all());
		test.write("inv3.php", OK_FUNCTION);
		const programAnswer deleted = test.ft({"batch", "--allow-invalid", "inv3.php"},
			{.input = section("delete L4") + END});
		test.check("--allow-invalid covers batch edits", deleted.exit == 0, deleted.all());
		const programAnswer written = test.ft({"write", "--allow-invalid", "bad.php"}, {.input = "<?php\nfunction x() {\n"});
		test.check("--allow-invalid writes it anyway", written.exit == 0 && files::isFile("bad.php"), written.all());
	}

	void phpWrites(testCase& test) {
		if(process::find("php").empty()) return;
		const programAnswer bad = test.ft({"write", "bad.php"}, {.input = "<?php\nfunction x() {\n"});
		test.check("write refuses content that would not parse", bad.exit == 1 && !files::exists("bad.php"), bad.all());
		// To php -l this is a page without any PHP.
		const programAnswer entity = test.ft({"write", "entity.php"}, {.input = "&lt;?php\necho 1;\n"});
		test.check("write refuses an HTML-escaped php opening tag", entity.exit != 0 && entity.complains("HTML entity")
			&& !files::exists("entity.php"), entity.all());
		const programAnswer plain = test.ft({"write", "plain.php"}, {.input = "<?php\necho 1;\n"});
		test.check("write accepts a literal php opening tag", plain.exit == 0 && files::exists("plain.php"), plain.all());
	}

	// A script without an extension is told by its first line.
	void phpWithoutExtension(testCase& test) {
		if(process::find("php").empty()) return;
		const std::string script = "#!/usr/bin/env php\n" + OK_FUNCTION;
		checkRefusal(test, "an extensionless php script is syntax-checked", {.file = "clitool", .content = script,
			.payload = breakingEdit(), .exit = 1, .words = "parse"});
		checkEdit(test, "a valid edit to an extensionless php script still applies", {.file = "clitool2", .before = script,
			.payload = replacing("\treturn 1;", "\treturn 2;"), .after = text::replace("return 1;", "return 2;", script)});
	}

	void phpInSeveralFiles(testCase& test) {
		if(process::find("php").empty()) return;
		test.write("m1.php", "<?php\nfunction a() {\n    return 1;\n}\n");
		test.write("m2.php", "<?php\nfunction b() {\n    return 2;\n}\n");
		const programAnswer half = test.ft({"batch", "m1.php", "m2.php"},
			{.input = replacing("in m1.php", "return 1;", "return 11;")
			+ replacing("in m2.php", "return 2;", "$broken = ;") + END});
		test.check("multi-file batch fails when one file would not parse", half.exit != 0, half.all());
		test.check("the unparseable file is left untouched",
			test.read("m2.php") == "<?php\nfunction b() {\n    return 2;\n}\n", half.all());
		test.check("a sibling that parses is still written",
			test.read("m1.php") == "<?php\nfunction a() {\n    return 11;\n}\n", half.all());
	}

	void jsonEdits(testCase& test) {
		checkRefusal(test, "invalid JSON is caught", {.file = "conf.json", .content = "{\"a\": 1}\n",
			.payload = replacing("{\"a\": 1}", "{\"a\": 1,,}"), .exit = 1, .words = "json"});
	}

	// The commands that stream a file check the result of every file before they replace the first.
	void streamedEdits(testCase& test) {
		const std::string valid = "{\"a\": 1, \"b\": 2}\n";
		test.write("one.json", valid);
		test.write("two.txt", "\"a\": 1\n");
		const Strings breaking = {"replace", "\"a\": 1", "\"a\": 1,", "two.txt", "one.json"};
		const programAnswer refused = test.ft(breaking);
		test.check("ft replace refuses a result that would not parse", refused.exit == 1
			&& refused.complains("one.json would not parse") && refused.complains("--allow-invalid"), refused.all());
		test.check("and writes none of the files", test.read("one.json") == valid && test.read("two.txt") == "\"a\": 1\n");
		const programAnswer lines = test.ft({"setlines", "one.json", "1", "1"}, {.input = "{\"a\": 1,,}\n"});
		test.check("so does ft setlines", lines.exit == 1 && test.read("one.json") == valid, lines.all());

		Strings allowed = breaking;
		allowed.insert(allowed.begin() + 1, "--allow-invalid");
		test.same("--allow-invalid writes it", test.ft(allowed).exit, 0);
		test.same("as it was asked", test.read("one.json"), "{\"a\": 1,, \"b\": 2}\n");
	}

	void pythonEdits(testCase& test) {
		const std::string store = "class Store:\n    def add(self, item):\n        self.items.append(item)\n";
		const std::string method = "    def add(self, item):\n        self.items.append(item)";
		const std::string added = "\n\n    def size(self):\n        return len(self.items)";
		checkEdit(test, "a well-formed python edit is written", {.file = "ok.py", .before = store,
			.payload = replacing(method, method + added) + END, .after = "class Store:\n" + method + added + "\n"});
		checkRefusal(test, "a genuinely unparseable python edit is refused", {.file = "broken.py",
			.content = "def f():\n    x = 1\n", .payload = replacing("x = 1", "x = (1") + END, .exit = 1, .words = "python"});
		test.same("the refused python edit writes nothing", test.read("broken.py"), "def f():\n    x = 1\n");
		const programAnswer fresh = test.ft({"write", "fresh.py"}, {.input = "def g():\n  a = 1\n    b = 2\n"});
		test.check("ft write refuses a syntactically broken python file", fresh.exit != 0 && !files::exists("fresh.py"),
			fresh.all());
	}

	// Every checker would read such a name as its options.
	void nameWithDash(testCase& test) {
		test.write("-n.sh", "echo a\n");
		const programAnswer edited = test.ft({"rereplace", "--", "echo a", "echo b", "-n.sh"});
		test.check("a file whose name starts with a dash is edited", edited.exit == 0, edited.all());
		const programAnswer broken = test.ft({"rereplace", "--", "echo b", "if then", "-n.sh"});
		test.check("and its syntax is checked", broken.exit == 1 && broken.complains("would not parse"), broken.all());
	}

	const testGroup GROUP("unit", {{"PHP edits are checked", phpEdits}, {"an invalid result on request", allowedInvalid},
		{"PHP files written are checked", phpWrites}, {"PHP without an extension is checked", phpWithoutExtension},
		{"PHP checked in several files", phpInSeveralFiles}, {"JSON edits are checked", jsonEdits},
		{"streamed edits are checked", streamedEdits}, {"Python is checked", pythonEdits},
		{"a name that starts with a dash", nameWithDash}});
}
