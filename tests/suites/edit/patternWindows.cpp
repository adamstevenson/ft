// rereplace with a window whose . takes newlines too, and text that only a PHP file must not start with.
#include "editChecks.h"
#include "files.h"

namespace {
	using namespace editChecks;

	void dotsInAWindow(testCase& test) {
		const std::string four = "a1\nxx\nyy\nb1\n";
		const programAnswer tooLong = runReplace(test, four, {"rereplace", "--window", "2", "-s", "a.*b", "Z"});
		test.check("a match longer than the window is none with -s either", tooLong.exit == 2
			&& test.read("replaced.txt") == four, tooLong.all());
		test.same("one that fits is replaced",
			replaced(test, four, {"rereplace", "--window", "4", "-s", "a.*b", "Z"}), "Z1\n");
		test.same("^ stands at each line",
			replaced(test, "a\nx\nb\n", {"rereplace", "--window", "3", "-s", "^x\\n", "Z"}), "a\nZb\n");
		test.same("-s alone takes the whole file", replaced(test, four, {"rereplace", "-s", "a.*b", "Z"}), "Z1\n");
	}

	void escapedTag(testCase& test) {
		const std::string text = "&lt;?xml starts a declaration.\n";
		for(const std::string& name : Strings{"note.md", "note.txt", "NOTE"}) {
			const programAnswer written = test.ft({"write", name}, {.input = text});
			test.check(name + " may start with an escaped <?", written.exit == 0 && test.read(name) == text,
				written.all());
		}
		for(const std::string& name : Strings{"page.php", "script"}) {
			const programAnswer refused = test.ft({"write", name}, {.input = "&lt;?php\necho 1;\n"});
			test.check(name + " may not with <?php", refused.exit == 1 && refused.complains("HTML entity")
				&& !files::exists(name), refused.all());
		}
	}

	const testGroup GROUP("edit", {{"a window with dots for newlines", dotsInAWindow},
		{"an escaped tag at the start", escapedTag}});
}
