// What mv, cp, rm, mkdir and link once got wrong about where a path leads and what is there.
#include "fileTrees.h"

#include <unistd.h>

namespace {
	using namespace fileTrees;

	struct refusedMove {
		std::string label;
		Strings arguments;
		std::string words;
	};

	// Each set of moves would lose a file or stop half way: it is refused, and nothing has changed.
	void refusedMoves(testCase& test) {
		const tree before = {{"src/a", "in src"}, {"b", "beside"}, {"out/", ""}, {"d/f", "in d"},
			{"x", "x"}, {"y", "y"}, {"z", "z"}};
		const std::vector<refusedMove> cases = {
			{"a file onto one an earlier folder brings", {"mv", "--parents", "--pairs", "src", "dst", "b", "dst/a"},
				"src/a and b would both land on dst/a; nothing was moved"},
			{"the same inside an existing folder", {"mv", "--pairs", "src", "out", "b", "out/src/a"},
				"src/a and b would both land on out/src/a; nothing was moved"},
			{"the same with force", {"mv", "--force", "--parents", "--pairs", "src", "dst", "b", "dst/a"},
				"would both land on dst/a; nothing was moved"},
			{"a folder where an earlier file made one", {"mv", "--parents", "--pairs", "b", "dst/b", "src", "dst"},
				"dst/ would be there before src, and a move does not merge folders"},
			{"a file after the folder it is in", {"mv", "d", "d/f", "out"}, "Name d/f first"},
			{"the same in pairs", {"mv", "--pairs", "d", "e", "d/f", "g"}, "d/f would be gone with d before its turn"},
			{"a file named twice", {"mv", "--pairs", "x", "out", "./x", "new"}, "is named twice; nothing was moved"},
			{"two files that swap their names", {"mv", "--force", "--pairs", "x", "y", "y", "x"},
				"Move one of them to a third name"},
			{"a file whose place is taken before", {"mv", "--force", "--pairs", "x", "y", "y", "z"}, "Name y first"},
			{"a move into a folder that is gone by then", {"mv", "--pairs", "out", "elsewhere", "x", "out/x"},
				"the folder out does not exist"},
			{"copies of two files to one place", {"cp", "--parents", "--pairs", "src", "dst", "b", "dst/a"},
				"src/a and b would both land on dst/a; nothing was copied. force=true"},
			{"a file to a path that names a folder", {"mv", "--pairs", "x", "nowhere/"}, "is not an existing folder"},
		};
		for(const refusedMove& move : cases) {
			const std::string path = make(test, move.label, before);
			const Json contents = asJson(contentsOf(path));
			test.answers("refused: " + move.label, test.ft(move.arguments, {.folder = path}), 1, move.words);
			test.same("and nothing is changed: " + move.label,
				Json::list({asJson(contentsOf(path)), files::isFolder(path + "/out"), files::isFolder(path + "/dst")}),
				Json::list({contents, true, false}));
		}
	}

	struct doneMove {
		std::string label;
		Strings arguments;
		tree after;
	};

	// Sets of moves that lose nothing are done, in the order given, and leave these files.
	void doneMoves(testCase& test) {
		const tree before = {{"src/a", "a"}, {"b", "b"}, {"c/old", "old"}, {"d/new", "new"}};
		const std::vector<doneMove> cases = {
			{"a folder, then a file into it", {"mv", "--parents", "--pairs", "src", "dst", "b", "dst/b"},
				{{"c/old", "old"}, {"d/new", "new"}, {"dst/a", "a"}, {"dst/b", "b"}}},
			{"a file out of a folder, then the folder", {"mv", "--pairs", "src/a", "a", "src", "dst"},
				{{"a", "a"}, {"b", "b"}, {"c/old", "old"}, {"d/new", "new"}}},
			{"a chain that frees each place first", {"mv", "--pairs", "b", "e", "src/a", "b"},
				{{"b", "a"}, {"c/old", "old"}, {"d/new", "new"}, {"e", "b"}}},
			{"one folder in the place of another", {"mv", "--pairs", "c", "e", "d", "c"},
				{{"b", "b"}, {"c/new", "new"}, {"e/old", "old"}, {"src/a", "a"}}},
			{"a file where a moved folder had one", {"mv", "--parents", "--pairs", "c", "e", "b", "c/old"},
				{{"c/old", "b"}, {"d/new", "new"}, {"e/old", "old"}, {"src/a", "a"}}},
			{"a folder copied, then a file into it", {"cp", "--parents", "--pairs", "src", "dst", "b", "dst/deep/b"},
				{{"b", "b"}, {"c/old", "old"}, {"d/new", "new"}, {"dst/a", "a"}, {"dst/deep/b", "b"}, {"src/a", "a"}}},
			{"a later copy over an earlier one, with force", {"cp", "--force", "--pairs", "src", "dst", "b", "dst/a"},
				{{"b", "b"}, {"c/old", "old"}, {"d/new", "new"}, {"dst/a", "b"}, {"src/a", "a"}}},
		};
		for(const doneMove& move : cases) {
			const std::string path = make(test, move.label, before);
			const programAnswer answer = test.ft(move.arguments, {.folder = path});
			test.answers("done: " + move.label, answer, 0, "done");
			test.same("and every file is there: " + move.label, asJson(contentsOf(path)), asJson(move.after));
			if(move.arguments[0] != "mv") continue;
			test.check("and none is called replaced: " + move.label, !text::contains(answer.all(), "replaced"), answer.all());
		}
	}

	// cp --force of a folder over one whose file is the source's own under another name.
	void sameFileInside(testCase& test) {
		std::string path = make(test, "same", {{"s/", ""}, {"q/s/f", "precious"}});
		test.makeLink("../q/s/f", "same/s/f");
		test.answers("cp --force does not put a link over the file it leads to, met in a folder",
			test.ft({"cp", "--force", "s", "q"}, {.folder = path}), 1, "s/f and q/s/f are the same file; nothing was changed");
		test.same("and the file is left", test.read("same/q/s/f"), "precious");

		path = make(test, "linked", {{"real/deep/", ""}, {"real/x", "precious"}});
		test.makeLink("real/deep", "linked/short");
		test.makeLink("short/../x", "linked/link");
		for(const std::string command : {"mv", "cp"}) {
			test.answers(command + " --force sees through .. behind a linked folder",
				test.ft({command, "--force", "link", "real/x"}, {.folder = path}), 1, "are the same file");
		}
		test.same("and that file is left", test.read("linked/real/x"), "precious");
	}

	void repeatedPaths(testCase& test) {
		make(test, "rm", {{"one", "1"}, {"d/a.tmp", "1"}, {"d/b.tmp", "2"}});
		test.answers("rm of one file in two spellings", test.ft({"rm", "rm/one", "./rm/d/../one"}), 0, "deleted");
		test.answers("rm by a rule in one folder given twice", test.ft({"rm", "--name", "*.tmp", "rm/d", "./rm/d"}), 0,
			"deleted 2 files");
		const std::string path = make(test, "links", {{"one", "1"}});
		::link((path + "/one").c_str(), (path + "/twin").c_str());
		test.makeLink("one", "links/link");
		test.answers("two hard links and a link are three files", test.ft({"rm", "links/one", "links/twin", "links/link"}), 0,
			"deleted 3 files");
		make(test, "mv", {{"d/a.tmp", "1"}, {"out/", ""}});
		test.answers("mv by a rule in one folder given twice",
			test.ft({"mv", "--name", "*.tmp", "mv/d", "./mv/d", "mv/out/"}), 0,
			"moved 1 path");
	}

	void madeFolders(testCase& test) {
		const std::string path = make(test, "made", {});
		test.answers("mkdir takes .. behind a new folder", test.ft({"mkdir", "made/n/new/../b"}), 0, "(3 new folders)");
		test.check("and makes both", files::isFolder(path + "/n/new") && files::isFolder(path + "/n/b"));
		test.answers("and .", test.ft({"mkdir", "made/q/./z/./y"}), 0, "(3 new folders)");
		test.check("which it makes", files::isFolder(path + "/q/z/y"));
	}

	void targetsOfLinks(testCase& test) {
		if(::getuid() == 0) return;
		make(test, "links", {{"real/x", "right\n"}, {"x", "wrong one\n"}, {"real/deep/", ""}, {"shut/f", "x"}});
		test.makeLink("real/deep", "links/short");
		test.makeLink("short/../x", "links/L");
		test.makeLink("short/..", "links/up");
		test.makeLink("shut/f", "links/hidden");
		test.answers(".. in a link counts from the folder before it", test.ft({"link", "links/L"}), 0,
			"real/x, a file of 6 bytes");
		test.answers("also at its end", test.ft({"link", "links/up"}), 0, test.folder() + "/links/real, a");
		test.answers("stat calls it no /proc link", test.ft({"stat", "links/L"}), 0, "a symlink");

		test.makeFolder("links/shut", 0);
		const std::string words = "which cannot be looked at (Permission denied)";
		test.answers("link says that a target is out of reach", test.ft({"link", "links/hidden"}), 0, words);
		test.answers("so does stat", test.ft({"stat", "links/hidden"}), 0, words);
		test.answers("it is not counted as broken", test.ft({"link", "--broken", "links"}), 2,
			"cannot look at the targets of links/hidden");
		const programAnswer listed = test.ft({"ls", "links"});
		test.check("nor by ls", !text::contains(listed.all(), "broken"), listed.all());
		test.answers("which says so", listed, 0, "(no access)");
	}

	const testGroup GROUP("files", {{"refused moves", refusedMoves}, {"done moves", doneMoves},
		{"the same file inside a folder", sameFileInside}, {"paths given twice", repeatedPaths},
		{"made folders", madeFolders}, {"targets of links", targetsOfLinks}});
}
