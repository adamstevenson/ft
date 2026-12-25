// A hunt for bugs at the edges: one file under two names, the edges of a chunk, files with next to nothing in them.
#include "files.h"
#include "testCase.h"

namespace {
	const std::string B = "@@ft-hunt-3c4d5e6f7a@@";
	// How much of a file ft reads at a time.
	constexpr long long CHUNK = 4194304;
	// 256 MB for the work, over the room the program itself takes.
	constexpr long long ROOMY_KILOBYTES = 256 * 1024 + 65536;

	std::string replacing(const std::string& anchor, const std::string& with) {
		return B + " replace\n" + anchor + "\n" + B + " with\n" + with + "\n";
	}

	std::string toldOf(const programAnswer& answer) {
		return "exit=" + std::to_string(answer.exit) + " " + answer.errors;
	}

	void oneFileUnderTwoNames(testCase& test) {
		test.write("dup.txt", "count\n");
		const programAnswer twice = test.ft({"batch", "dup.txt", "dup.txt"}, {.input = replacing("count", "ONE")});
		test.check("same file twice in a batch", twice.exit != 0 || test.read("dup.txt") == "ONE\n",
			toldOf(twice) + test.read("dup.txt"));
		const std::string alias = test.folder() + "/alias.txt";
		const std::string dotted = test.folder() + "/./alias.txt";
		test.write("alias.txt", "x\n");
		const programAnswer aliased = test.ft({"batch", alias, dotted}, {.input = replacing("x", "Y")});
		test.check("two paths to one file", aliased.exit != 0 || test.read("alias.txt") == "Y\n",
			toldOf(aliased) + test.read("alias.txt"));
		test.write("real.txt", "s\n");
		test.makeLink(test.pathOf("real.txt"), "lnk.txt");
		const programAnswer linked = test.ft({"batch", "real.txt", "lnk.txt"}, {.input = replacing("s", "S")});
		test.check("symlink and target in one batch", linked.exit != 0 || test.read("real.txt") == "S\n",
			toldOf(linked) + test.read("real.txt"));
	}

	void theEdgeOfAChunk(testCase& test) {
		test.write("chunk.txt", text::repeat("a", CHUNK - 3) + "NEEDLE" + text::repeat("b", 1000) + "\n");
		const programAnswer straddling = test.ft({"replace", "NEEDLE", "FOUND", "chunk.txt"},
			{.addressSpaceKilobytes = ROOMY_KILOBYTES});
		test.check("literal match across a 4MB chunk edge",
			straddling.exit == 0 && text::contains(test.read("chunk.txt"), "FOUND"), toldOf(straddling));
		test.write("mb.txt", text::repeat("x", CHUNK - 1) + "é MARK\n");
		const programAnswer split = test.ft({"replace", "MARK", "DONE", "mb.txt"},
			{.addressSpaceKilobytes = ROOMY_KILOBYTES});
		const std::string left = test.read("mb.txt");
		test.check("multibyte char at the chunk edge",
			split.exit == 0 && text::contains(left, "DONE") && text::contains(left, "é"), toldOf(split));
	}

	void nextToNothing(testCase& test) {
		test.write("empty.txt", "");
		const int replaced = test.ft({"replace", "a", "b", "empty.txt"}).exit;
		const int batched = test.ft({"batch", "empty.txt"}, {.input = replacing("a", "b")}).exit;
		const int shown = test.ft({"show", "empty.txt"}).exit;
		const int searched = test.ft({"grep", "a", "empty.txt"}).exit;
		test.check("empty file handled by all commands",
			replaced == 2 && batched == 2 && (shown == 0 || shown == 1) && searched == 2,
			text::format("replace=%d batch=%d show=%d grep=%d", replaced, batched, shown, searched));
		test.write("nl.txt", "\n");
		const programAnswer blank = test.ft({"batch", "nl.txt"}, {.input = B + " delete\nnope\n" + B + "\n"});
		test.check("file of one blank line", blank.exit >= 0 && blank.exit <= 2, toldOf(blank));
		const programAnswer written = test.ft({"write", "--text", "", "blank.txt"});
		const bool isUnharmed = !files::isFile(test.pathOf("blank.txt")) || test.read("blank.txt") == "\n";
		test.check("write --text with empty string", (written.exit == 0 || written.exit == 1) && isUnharmed, toldOf(written));
	}

	void everyMatch(testCase& test) {
		test.write("allgone.txt", "z\nz\nz\n");
		const programAnswer gone = test.ft({"batch", "allgone.txt"}, {.input = B + " delete re all\n^z$\n" + B + "\n"});
		test.check("batch delete re all removes every line",
			gone.exit == 0 && files::isFile(test.pathOf("allgone.txt")) && test.read("allgone.txt").empty(),
			toldOf(gone) + test.read("allgone.txt"));
		std::string lines;
		for(int number = 1; number <= 500; number++) lines += "hit\nfill " + std::to_string(number) + "\n";
		test.write("many.txt", lines);
		const programAnswer many = test.ft({"batch", "many.txt"},
			{.input = B + " replace re all\n^hit$\n" + B + " with\nAFTER\n" + B + "\n"});
		test.check("batch replace re all across 500 matches",
			many.exit == 0 && text::countOf(test.read("many.txt"), "AFTER") == 500, toldOf(many));
	}

	void rangesAndReplacements(testCase& test) {
		test.write("rng.txt", "1\n2\n3\n");
		const int reversed = test.ft({"setlines", "rng.txt", "3", "1"}, {.input = "x\n"}).exit;
		const int fromNothing = test.ft({"batch", "rng.txt"}, {.input = B + " delete L0\n" + B + "\n"}).exit;
		test.check("degenerate ranges all refused",
			reversed == 1 && fromNothing != 0 && test.read("rng.txt") == "1\n2\n3\n",
			text::format("set=%d batch=%d", reversed, fromNothing));
		test.write("grow.txt", "cat\n");
		const programAnswer grown = test.ft({"replace", "cat", "concat", "grow.txt"});
		test.check("replacement containing the search text", grown.exit == 0 && test.read("grow.txt") == "concat\n",
			test.read("grow.txt"));
		test.write("win.txt", "a\nb\nc\nd\n");
		const programAnswer window = test.ft({"rereplace", "--window", "3", R"(a\nb\nc)", "X", "win.txt"});
		test.check("rereplace --window 3 across lines", window.exit == 0 && test.read("win.txt") == "X\nd\n",
			toldOf(window) + test.read("win.txt"));
	}

	const testGroup GROUP("hunt", {{"one file under two names", oneFileUnderTwoNames},
		{"the edge of a chunk", theEdgeOfAChunk},
		{"next to nothing", nextToNothing}, {"every match", everyMatch}, {"ranges and replacements", rangesAndReplacements}});
}
