// ft write, and that no writing command leaves a temporary file behind.
#include "answerWords.h"
#include "batchPayload.h"
#include "files.h"
#include "process.h"
#include "testCase.h"
#include "testEnvironment.h"

namespace {
	using namespace answerWords;

	void creates(testCase& test) {
		const programAnswer made = test.ft({"write", "new.txt"}, {.input = "hello\nworld\n"});
		test.check("write creates a file from stdin", made.exit == 0 && test.read("new.txt") == "hello\nworld\n", made.all());
		test.ft({"write", "--no-final-newline", "raw.txt"}, {.input = "one\ntwo"});
		test.same("write --no-final-newline keeps a missing final newline", test.read("raw.txt"), "one\ntwo");
		test.ft({"write", "cooked.txt"}, {.input = "one\ntwo"});
		test.same("write without it adds the final newline", test.read("cooked.txt"), "one\ntwo\n");
		const programAnswer empty = test.ft({"write", "empty.txt"});
		test.check("write with no content is refused", empty.exit == 1 && !files::exists("empty.txt"), empty.all());

		const programAnswer orphan = test.ft({"write", "deep/a/b.txt"}, {.input = "x\n"});
		test.check("a missing parent directory is refused", orphan.exit == 1, orphan.all());
		const programAnswer parents = test.ft({"write", "--parents", "deep/a/b.txt"}, {.input = "x\n"});
		test.check("--parents creates the directories", parents.exit == 0 && test.read("deep/a/b.txt") == "x\n",
			parents.all());
	}

	void overwrites(testCase& test) {
		test.write("new.txt", "hello\nworld\n");
		const programAnswer refused = test.ft({"write", "new.txt"}, {.input = "clobber\n"});
		test.check("write refuses to overwrite by default", refused.exit == 1 && test.read("new.txt") == "hello\nworld\n",
			refused.all());
		test.check("the refusal names --force", refused.complains("--force"), refused.errors);
		const programAnswer forced = test.ft({"write", "--force", "new.txt"}, {.input = "replaced\n"});
		test.check("write --force overwrites", forced.exit == 0 && test.read("new.txt") == "replaced\n", forced.all());
		test.check("a rewrite that changes every line adds no note", !forced.says("note:"), forced.output);
		test.write("mostly.php", "<?php\n$a = 1;\n$b = 2;\n$c = 3;\n");
		const programAnswer mostly = test.ft({"write", "--force", "mostly.php"},
			{.input = "<?php\n$a = 1;\n$b = 20;\n$c = 3;\n"});
		test.check("a rewrite that keeps most lines says how many, and points to ft batch",
			mostly.exit == 0 && hasAll(mostly.output, {"note: 3 of these 4 lines were already in the file",
			"ft batch on the 1 that changed"}), mostly.all());

		// Renaming the new file over the link would orphan the real one.
		test.write("target.txt", "orig\n");
		test.makeLink(test.pathOf("target.txt"), "link.txt");
		const programAnswer linked = test.ft({"write", "--force", "link.txt"}, {.input = "rewritten\n"});
		test.check("write --force writes through the symlink", linked.exit == 0 && test.read("target.txt") == "rewritten\n",
			linked.all());
		test.check("write --force leaves the symlink a symlink", files::isLink("link.txt"), "link became a regular file");
	}

	void flags(testCase& test) {
		const programAnswer noDiff = test.ft({"write", "--no-diff", "nd1.txt"}, {.input = "x\n"});
		test.check("write accepts --no-diff as a no-op", noDiff.exit == 0 && test.read("nd1.txt") == "x\n", noDiff.all());
		const programAnswer late = test.ft({"write", "nd2.txt", "--no-diff"}, {.input = "x\n"});
		test.check("--no-diff after the file is named as a late flag", late.exit == 1
			&& late.complains("'--no-diff' is a flag but appears after") && !files::exists("nd2.txt"), late.all());
		const programAnswer unknown = test.ft({"write", "--bogus", "nd3.txt"}, {.input = "x\n"});
		test.check("a usage error names the unknown flag and the real ones", unknown.exit == 1
			&& hasAll(unknown.errors, {"'--bogus' is not a flag of ft write", "--force"}), unknown.all());
		const programAnswer bare = test.ft({"write"}, {.input = "x\n"});
		test.check("a usage error with no stray flag gets no flag note", bare.exit == 1 && bare.complains("usage")
			&& !bare.complains("is not a flag"), bare.all());

		test.answers("a last line without a line break counts",
			test.ft({"write", "--no-final-newline", "open.txt"}, {.input = "one\ntwo"}), 0, "created 2 line(s)");

		const programAnswer help = test.ft({"help", "write"});
		test.check("help write documents --no-final-newline", help.says("--no-final-newline"), help.output);
		test.check("write is documented in help", help.exit == 0 && help.says("--force"), help.all());
	}

	void temporaryFiles(testCase& test) {
		if(process::find("php").empty()) return;
		test.write("work/a.txt", "one\n");
		const std::string temporary = test.newFolder();
		testEnvironment::set("TMPDIR", temporary);
		const programAnswer valid = test.ft({"write", "work/good.php"}, {.input = "<?php\necho 1;\n"});
		const programAnswer invalid = test.ft({"write", "work/bad.php"}, {.input = "<?php\necho (;\n"});
		const programAnswer batch = test.ft({"batch", "--diff", "work/a.txt"},
			{.input = batchPayload::replacing("one", "two") + batchPayload::END});
		const programAnswer diff = test.ft({"diff", "--stdin", "work/a.txt"}, {.input = "three\n"});
		test.check("write, a refused write, batch and diff each did their work", valid.exit == 0 && invalid.exit == 1
			&& batch.exit == 0 && diff.says("three"), valid.errors + invalid.errors + batch.errors + diff.errors);
		const Strings leftInTemporary = files::names(temporary).value_or(Strings{"unreadable"});
		const Strings leftBeside = files::names("work").value_or(Strings());
		test.check("and none left a file in the temp folder or beside its target", leftInTemporary.empty()
			&& leftBeside == Strings{"a.txt", "good.php"},
			text::join(" ", leftInTemporary) + " | " + text::join(" ", leftBeside));
	}

	const testGroup GROUP("unit", {{"write", creates}, {"write over a file", overwrites}, {"write flags", flags},
		{"no temporary file is left", temporaryFiles}});
}
