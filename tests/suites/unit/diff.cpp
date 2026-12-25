// ft diff: two files, a file and a text, two folders, and a file and its version in git.
#include "files.h"
#include "gitRepository.h"
#include "recordMode.h"
#include "regex.h"
#include "testCase.h"
#include "testEnvironment.h"

namespace {
	const std::string TEN_LINES = "one\ntwo\nthree\nfour\nfive\nsix\nseven\neight\nnine\nten\n";
	const std::string OTHER_LINES = "one\nTWO\nthree\nfour\nfive\nsix\nseven\neight\nnine\nten\neleven\n";

	void files(testCase& test) {
		test.write("a.txt", TEN_LINES);
		test.write("b.txt", OTHER_LINES);
		const programAnswer run = test.ft({"diff", "a.txt", "b.txt"});
		test.check("diff counts the places and lines first, then shows the unified diff", run.exit == 0
			&& text::startsWith(run.output, "a.txt and b.txt differ in 2 places (+2 −1 lines)\n") && run.says("\n+TWO\n"),
			run.all());
		const programAnswer same = test.ft({"diff", "a.txt", "a.txt"});
		test.check("diff of identical files says so and exits 2", same.exit == 2 && same.says("identical"), same.all());
		const recordedCall record = recordedCall::of(test, {"diff", "a.txt", "b.txt"});
		test.check("diff records the diff lines as data", text::contains(record.data, "-two\n+TWO\n")
			&& !text::contains(record.data, "differ in"), record.printed);
		const programAnswer given = test.ft({"diff", "--stdin", "a.txt"}, {.input = OTHER_LINES});
		test.check("diff compares a file with text on stdin", given.says("differ in 2 places"), given.all());
		test.write("-l", OTHER_LINES);
		test.answers("a file named like an option of diff is a file", test.ft({"diff", "--", "-l", "a.txt"}), 0,
			"differ in 2 places");
		test.answers("for the diff of an edit too",
			test.ft({"replace", "--diff", "--", "TWO", "2", "-l"}), 0, "\n-TWO\n+2\n");
	}

	void invisibleDifferences(testCase& test) {
		test.write("a.txt", TEN_LINES);
		test.write("crlf.txt", text::replace("\n", "\r\n", TEN_LINES));
		const programAnswer endings = test.ft({"diff", "a.txt", "crlf.txt"});
		test.check("diff names line endings when the text is the same", endings.says("same text") && endings.says("CRLF"),
			endings.all());
		test.write("trail.txt", "one\ntwo  \nthree\nfour\nfive\nsix\nseven\neight\nnine\nten");
		const programAnswer trailing = test.ft({"diff", "a.txt", "trail.txt"});
		test.check("diff names trailing whitespace and a missing final newline",
			trailing.says("trailing whitespace on 1 line (2)") && trailing.says("final newline"), trailing.all());
		test.write("tabs.txt", "if(x) {\n\treturn;\n}\n");
		test.write("spaces.txt", "\xEF\xBB\xBFif(x) {\n    return;\n}\n");
		const programAnswer indented = test.ft({"diff", "tabs.txt", "spaces.txt"});
		test.check("diff names a BOM and tabs against spaces", indented.says("BOM") && indented.says("tabs vs spaces"),
			indented.all());
	}

	void folders(testCase& test) {
		for(const std::string& side : Strings{"left", "right"}) {
			test.write(side + "/same.txt", "x\n");
			test.write(side + "/sub/same2.txt", "x\n");
		}
		test.write("left/changed.txt", "a\nb\n");
		test.write("right/changed.txt", "a\nc\nd\n");
		test.write("left/sub/deep/one.txt", "1\n");
		test.write("left/sub/deep/two.txt", "2\n");
		test.write("right/new.txt", "n\n");
		const programAnswer run = test.ft({"diff", "left", "right"});
		test.check("diff of folders counts each kind of difference first", run.exit == 0 && text::startsWith(run.output,
			"left/ and right/: 1 differs, 1 only in left, 1 only in right, 2 identical"), run.all());
		test.check("diff of folders gives a differing file its line counts and folds a folder found on one side only",
			regex::matches("~^  changed\\.txt\\s+\\+2 −1$~mu", run.output) && run.says("sub/deep/ (2 files)")
			&& run.says("new.txt"), run.output);
		const recordedCall record = recordedCall::of(test, {"diff", "left", "right"});
		test.check("diff of folders records path, state and counts",
			text::contains(record.data, "changed.txt\tdiffers\t2\t1\n")
			&& text::contains(record.data, "new.txt\tonly in right"), record.printed);
	}

	void linkedFolder(testCase& test) {
		test.write("left/real/f1", "x");
		test.makeLink("real", "left/a");
		for(const std::string& name : Strings{"real/f1", "a/f1", "a/f2", "a/sub/f3"}) test.write("right/" + name, "x");
		const programAnswer run = test.ft({"diff", "left", "right"});
		test.check("a folder that is a link on the other side is one entry",
			run.says("  a/ (3 files)\n") && !run.says("a/f1") && !run.says("a/sub"), run.output);
	}

	void oddNamesInFolders(testCase& test) {
		test.write("left/two\nlines", "--- a\n--- b\nc\n");
		test.write("right/two\nlines", "+++ d\nc\n");
		test.write("left/only\nhere", "x");
		const programAnswer run = test.ft({"diff", "left", "right"});
		test.check("a line break in a name leaves its row whole, and lines of + and - are counted",
			regex::matches(R"(~^  two\\nlines +\+1 −2$~mu)", run.output) && run.says("  only\\nhere\n"), run.output);
		const recordedCall record = recordedCall::of(test, {"diff", "left", "right"});
		test.check("in the data too", text::contains(record.data, "two\\nlines\tdiffers\t1\t2\n"), record.printed);
	}

	void linkedFile(testCase& test) {
		const gitRepository repository("repo");
		test.write("repo/kept.txt", "one\n");
		repository.git({"add", "kept.txt"});
		repository.commit("first");
		test.write("repo/kept.txt", "one\ntwo");
		test.makeLink("repo/kept.txt", "alias.txt");
		test.answers("diff --git takes a link for the file it leads to", test.ft({"diff", "--git", "alias.txt"}), 0,
			"differ in 1 place");
		test.write("repo/loose.txt", "one\ntwo");
		test.answers("a last line without a line break counts", test.ft({"diff", "--git", "repo/loose.txt"}), 2,
			"2 lines on disk");
		test.answers("an option is no ref", test.ft({"diff", "--ref", "--output=written", "repo/kept.txt"}), 1,
			"--ref takes a commit");
		test.check("and git does not get it", files::matching("repo/written*").empty() && !files::exists("written"));
		test.answers("stdin and git are two texts to compare with",
			test.ft({"diff", "--stdin", "--git", "repo/kept.txt"}, {.input = "x\n"}), 1, "not both");
	}

	void brokenDiff(testCase& test) {
		test.write("bin/diff", "#!/bin/sh\necho 'no space' >&2\nexit 2\n", 0755);
		test.write("a.txt", "one\n");
		test.write("b.txt", "two\n");
		const std::string path = test.pathOf("bin") + ":/usr/bin:/bin";
		const programOptions options = {.environment = testEnvironment::with({{"PATH", path}})};
		test.answers("ft diff gives diff's own reason", test.ft({"diff", "a.txt", "b.txt"}, options), 1,
			"diff failed: no space");
		test.answers("an edit says that its diff is missing",
			test.ft({"replace", "--diff", "one", "three", "a.txt"}, options), 0,
			"there is no diff to show of a.txt: diff failed: no space");
		test.same("and is made", test.read("a.txt"), "three\n");
	}

	void againstGit(testCase& test) {
		const gitRepository repository("repo");
		test.write("repo/kept.txt", "one\nmore\n");
		repository.git({"add", "kept.txt"});
		repository.commit("first");
		test.write("repo/kept.txt", "one\nmore\nadded\n");
		test.write("repo/loose.txt", "untracked\n");
		const programAnswer changed = test.ft({"diff", "--git", "repo/kept.txt"});
		test.check("diff --git compares a file with its version at HEAD", changed.exit == 0
			&& text::startsWith(changed.output, "repo/kept.txt at HEAD and repo/kept.txt differ in 1 place (+1"), changed.all());
		const programAnswer loose = test.ft({"diff", "--git", "repo/loose.txt"});
		test.check("diff --git says when a file is not in the ref", loose.says("not in HEAD"), loose.all());
	}

	const testGroup GROUP("unit", {{"diff of files", files}, {"diff of what does not show", invisibleDifferences},
		{"diff of folders", folders}, {"diff of folders where one has a link", linkedFolder},
		{"diff of folders with odd names", oddNamesInFolders}, {"diff against git", againstGit},
		{"diff of a linked file against git", linkedFile}, {"a diff program that fails", brokenDiff}});
}
