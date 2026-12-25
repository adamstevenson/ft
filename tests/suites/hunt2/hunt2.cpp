// The second hunt: payloads pasted from elsewhere, paths that are no file, and the last line of a file.
#include "files.h"
#include "testCase.h"

namespace {
	const std::string B = "@@ft-hunt2-8899aabbcc@@";

	std::string replacing(const std::string& anchor, const std::string& with) {
		return B + " replace\n" + anchor + "\n" + B + " with\n" + with + "\n";
	}

	std::string toldOf(const programAnswer& answer) {
		return "exit=" + std::to_string(answer.exit) + " " + answer.errors;
	}

	void payloadsFromElsewhere(testCase& test) {
		// As a Windows editor ends its lines.
		test.write("crlfpay.txt", "alpha\n");
		const programAnswer pasted = test.ft({"batch", "crlfpay.txt"},
			{.input = B + " replace\r\nalpha\r\n" + B + " with\r\nbeta\r\n"});
		test.check("CRLF-terminated stdin payload",
			pasted.exit == 0 || text::contains(text::lower(pasted.errors), "boundary"), toldOf(pasted));
		test.write("ws.txt", "a\n");
		const programAnswer spaced = test.ft({"batch", "ws.txt"}, {.input = B + " replace \na\n" + B + " with \nb\n"});
		test.check("trailing space after the directive", spaced.exit == 0 && test.read("ws.txt") == "b\n", toldOf(spaced));
		test.write("tabdir.txt", "a\n");
		const programAnswer tabbed = test.ft({"batch", "tabdir.txt"}, {.input = B + "\treplace\na\n" + B + "\twith\nb\n"});
		test.check("tab between boundary and directive", tabbed.exit == 0 || tabbed.exit == 1, toldOf(tabbed));
		test.write("blank.txt", "x\n");
		const programAnswer blank = test.ft({"batch", "blank.txt"}, {.input = replacing("x", "")});
		test.check("replacement of a single blank line", blank.exit == 0, toldOf(blank) + test.read("blank.txt"));
	}

	void pathsThatAreNoFile(testCase& test) {
		test.write("target.txt", "orig\n");
		test.makeLink(test.pathOf("target.txt"), "link.txt");
		const programAnswer forced = test.ft({"write", "--force", "link.txt"}, {.input = "rewritten\n"});
		test.check("write --force keeps a symlink a symlink",
			files::isLink(test.pathOf("link.txt")) && test.read("target.txt") == "rewritten\n",
			toldOf(forced) + test.read("target.txt"));
		test.makeFolder("adir");
		const programAnswer onFolder = test.ft({"write", "adir"}, {.input = "x\n"});
		test.check("write to a directory path is refused", onFolder.exit == 1 && files::isFolder(test.pathOf("adir")),
			toldOf(onFolder));
		test.write("afile", "x\n");
		const programAnswer through = test.ft({"write", "--parents", "afile/child.txt"}, {.input = "y\n"});
		test.check("--parents through a file component is refused", through.exit == 1 && files::isFile(test.pathOf("afile")),
			toldOf(through));
		test.write("locked.txt", "secret\n");
		files::setMode(test.pathOf("locked.txt"), 0);
		const programAnswer locked = test.ft({"grep", "secret", "locked.txt"});
		test.check("unreadable file errors cleanly", files::isReadable(test.pathOf("locked.txt")) || locked.exit == 1,
			toldOf(locked));
	}

	void argumentsThatSayLittle(testCase& test) {
		test.write("spaces.txt", "a b\nc d\n");
		const programAnswer spaces = test.ft({"batch", "spaces.txt"}, {.input = replacing(" ", "-")});
		test.check("an all-whitespace anchor does not match everything",
			spaces.exit != 0 || text::countOf(test.read("spaces.txt"), "-") <= 1, toldOf(spaces) + test.read("spaces.txt"));
		test.write("g.txt", "x\n");
		const programAnswer empty = test.ft({"grep", "", "g.txt"});
		test.check("empty grep pattern behaves sanely", empty.exit >= 0 && empty.exit <= 2, toldOf(empty));
		test.write("strip.txt", "keep[cut]end\n");
		const programAnswer stripped = test.ft({"replace", "[cut]", "", "strip.txt"});
		test.check("empty replacement removes the text", stripped.exit == 0 && test.read("strip.txt") == "keepend\n",
			toldOf(stripped) + test.read("strip.txt"));
	}

	void aDryRun(testCase& test) {
		test.write("d1.txt", "q\n");
		test.write("d2.txt", "q\n");
		const programAnswer dry = test.ft({"batch", "--dry", "d1.txt", "d2.txt"}, {.input = replacing("q", "Q")});
		test.check("--dry over several files writes nothing", test.read("d1.txt") == "q\n" && test.read("d2.txt") == "q\n",
			toldOf(dry));
	}

	void theLastLine(testCase& test) {
		test.write("notrail.txt", "one\ntwo");
		const programAnswer deleted = test.ft({"batch", "notrail.txt"}, {.input = B + " delete\ntwo\n"});
		test.check("delete last line without trailing newline",
			deleted.exit == 0 && text::isOneOf(test.read("notrail.txt"), {"one\n", "one"}),
			toldOf(deleted) + test.read("notrail.txt"));
		test.write("mixed.txt", "a\r\nb\r\nc");
		const programAnswer mixed = test.ft({"replace", "b", "B", "mixed.txt"});
		test.check("CRLF file with a bare final line", mixed.exit == 0 && test.read("mixed.txt") == "a\r\nB\r\nc",
			toldOf(mixed) + test.read("mixed.txt"));
		test.write("eof.txt", "head\nEND");
		const programAnswer atEnd = test.ft({"batch", "eof.txt"}, {.input = replacing("END", "FIN")});
		test.check("anchor at EOF without trailing newline", atEnd.exit == 0 && test.read("eof.txt") == "head\nFIN",
			toldOf(atEnd) + test.read("eof.txt"));
	}

	const testGroup GROUP("hunt2", {{"payloads from elsewhere", payloadsFromElsewhere},
		{"paths that are no file", pathsThatAreNoFile}, {"arguments that say little", argumentsThatSayLittle},
		{"a dry run", aDryRun}, {"the last line", theLastLine}});
}
