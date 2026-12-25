// ft replace: one text for another in the files named.
#include "answerWords.h"
#include "batchPayload.h"
#include "files.h"
#include "testCase.h"

namespace {
	using namespace answerWords;

	constexpr long long PROGRAM_KILOBYTES = 65536;
	constexpr long long READ_BLOCK_BYTES = 4194304;

	// ft held to so many megabytes for its work, over what its code and libraries take.
	programOptions withinMegabytes(long long megabytes) {
		return {.addressSpaceKilobytes = megabytes * 1024 + PROGRAM_KILOBYTES};
	}

	void replaces(testCase& test) {
		const std::string renamed = "<?php\n$x = newName();\n$y = newName();\n";
		test.write("a.php", "<?php\n$x = oldName();\n$y = oldName();\n");
		const programAnswer answer = test.ft({"replace", "--diff", "oldName", "newName", "a.php"});
		test.same("replace rewrites the file", test.read("a.php"), renamed);
		test.same("replace exits 0 on change", answer.exit, 0);
		test.check("replace prints a diff", hasAll(answer.output, {"-$x = oldName();", "+$x = newName();"}), answer.output);
		test.check("replace prints a summary count", answer.says("2 replacement"), answer.output);

		const programAnswer missed = test.ft({"replace", "absent", "whatever", "a.php"});
		test.same("replace with no match exits 2", missed.exit, 2);
		test.same("replace with no match leaves file alone", test.read("a.php"), renamed);

		test.write("b.txt", "one newName two\n");
		const programAnswer several = test.ft({"replace", "newName", "finalName", "a.php", "b.txt"});
		test.check("replace covers multiple files", text::contains(test.read("a.php"), "finalName")
			&& text::contains(test.read("b.txt"), "finalName"), several.all());
		test.check("replace reports per-file counts", hasAll(several.output, {"a.php", "b.txt"}), several.output);
	}

	void flags(testCase& test) {
		test.write("dry.txt", "alpha\n");
		const programAnswer dry = test.ft({"replace", "--dry", "--diff", "alpha", "beta", "dry.txt"});
		test.same("replace --dry leaves the file alone", test.read("dry.txt"), "alpha\n");
		test.check("replace --dry still shows the diff", dry.says("+beta"), dry.output);
		test.same("replace --dry exits 0 when it would match", dry.exit, 0);

		test.write("expect.txt", "x x x\n");
		const programAnswer mismatch = test.ft({"replace", "--expect", "2", "x", "y", "expect.txt"});
		test.same("replace --expect mismatch exits 2", mismatch.exit, 2);
		test.same("replace --expect mismatch writes nothing", test.read("expect.txt"), "x x x\n");
		test.check("replace --expect mismatch reports the actual count", mismatch.complains("3"), mismatch.errors);
		test.ft({"replace", "--expect", "3", "x", "y", "expect.txt"});
		test.same("replace --expect match writes", test.read("expect.txt"), "y y y\n");
		test.write("lines.txt", "x\nx\nx\n");
		const programAnswer places = test.ft({"replace", "--expect", "2", "x", "y", "lines.txt"});
		test.check("G: a count mismatch lists where the matches are", hasInAnyCase(places.errors, "line"), places.errors);

		test.write("first.txt", "dup dup dup\n");
		test.ft({"replace", "--first", "dup", "uniq", "first.txt"});
		test.same("replace --first replaces only the first occurrence", test.read("first.txt"), "uniq dup dup\n");
	}

	void refusals(testCase& test) {
		test.write("good.txt", "target\n");
		const programAnswer missing = test.ft({"replace", "target", "hit", "good.txt", "missing.txt"});
		test.same("replace with a missing file exits 1", missing.exit, 1);
		test.check("replace with a missing file names it", missing.complains("missing.txt"), missing.errors);
		test.same("replace with a missing file writes nothing", test.read("good.txt"), "target\n");

		test.write("bin.dat", std::string("target\0binary\n", 14));
		const programAnswer binary = test.ft({"replace", "target", "hit", "bin.dat"});
		test.check("replace refuses binary files", binary.exit == 1 && binary.complains("binary"), binary.all());

		const programAnswer noFile = test.ft({"replace", "a", "b", "definitely-not-here.php"});
		test.check("I: a missing file names the directory searched", hasInAnyCase(noFile.errors, "cwd")
			|| hasInAnyCase(noFile.errors, "director"), noFile.errors);
		const programAnswer words = test.ft({"replace", "a", "b", "GROUNDED IN LIVE SEARCH DEMAND, JUL-AUG 2026"});
		test.check("I: text in the file slot is called out", hasInAnyCase(words.errors, "looks like text"), words.errors);
		test.answers("also with a slash before and in it",
			test.ft({"replace", "a", "b", "// the and/or of the four words"}), 1, "looks like text");
	}

	// As the folders of large projects have them, or of people with spaces in their names.
	void longPaths(testCase& test) {
		for(const std::string& folder : {text::repeat("modules/", 20), std::string("My own Projects of 2026/")}) {
			test.write(folder + "a.txt", "x\n");
			for(const std::string& start : {std::string(), test.folder() + "/"}) {
				const std::string missing = start + folder + "b.txt";
				test.answers("a missing file in " + folder + " is one", test.ft({"replace", "a", "b", missing}), 1,
					"no such file: " + missing);
				test.answers("and " + folder + " itself a folder", test.ft({"replace", "a", "b", start + folder}), 1,
					"this is a folder, and a file is needed");
			}
		}
	}

	// Old .class files are PHP text with Latin-1 bytes that are not UTF-8: no command goes by the extension, and the bytes
	// pass through matching and editing as they are.
	void latinClassFile(testCase& test) {
		const std::string body = "<?php\n// \xA9 V\xE9ritable\nclass jobBoard {\n"
			"\tfunction oldName() {\n\t\treturn 1;\n\t}\n}\n";
		test.write("jobBoard.class", body);
		const programAnswer found = test.ft({"grep", "oldName", "jobBoard.class"});
		test.check("grep reads a .class file", found.exit == 0 && hasAll(found.output, {"jobBoard.class", "\n4:"}),
			found.all());
		const programAnswer answer = test.ft({"replace", "oldName", "newName", "jobBoard.class"});
		test.same("replace edits a .class file", answer.exit, 0);
		test.same("replace leaves .class high bytes untouched", test.read("jobBoard.class"),
			text::replace("oldName", "newName", body));
	}

	void whatItKeeps(testCase& test) {
		test.write("notrail.txt", "keep me");
		test.ft({"replace", "keep", "kept", "notrail.txt"});
		test.same("replace preserves a missing trailing newline", test.read("notrail.txt"), "kept me");

		test.write("mode.sh", "run oldCmd\n", 0754);
		test.ft({"replace", "oldCmd", "newCmd", "mode.sh"});
		test.same("replace preserves file permissions", static_cast<int>(files::status("mode.sh")->st_mode & 0777), 0754);

		// Renaming the new file over the link would orphan the real one.
		test.write("real.txt", "target content\n");
		test.makeLink(test.pathOf("real.txt"), "link.txt");
		const programAnswer linked = test.ft({"replace", "target", "TARGET", "link.txt"});
		test.same("symlink edit exits 0", linked.exit, 0);
		test.same("symlink edit updates the target", test.read("real.txt"), "TARGET content\n");
		test.check("symlink edit keeps the link a link", files::isLink("link.txt"));

		// Renaming works in a folder that can be written, so the file's own permissions have to be looked at.
		test.write("ro.txt", "locked\n", 0444);
		const programAnswer locked = test.ft({"replace", "locked", "unlocked", "ro.txt"});
		test.check("single-edit commands refuse read-only too", locked.exit == 1 && test.read("ro.txt") == "locked\n",
			locked.all());
	}

	void contentLikeFlags(testCase& test) {
		test.write("i1.md", "- [Chess club social events](x.md) — old\n");
		const programAnswer prose = test.ft({"replace", "- [Chess club social events](x.md) — old",
			"- [Chess club](x.md) — new", "i1.md"});
		test.check("I: dash-leading prose is treated as content", prose.exit == 0, prose.errors);

		test.write("i2.css", "  --hero-img: url('a.webp');\n");
		const programAnswer css = test.ft({"replace", "--hero-img: url('a.webp');", "--hero-img: url('b.webp');", "i2.css"});
		test.check("I: a css custom property is treated as content", css.exit == 0, css.errors);
		// Flags are read from the front only, so a word that is none ends them and is content.
		const programAnswer bogus = test.ft({"replace", "--bogus", "x", "i2.css"});
		test.check("I: an unrecognised leading token becomes content", bogus.exit == 2, bogus.errors);

		test.write("inv2.php", "<?php\n$a = 1;\n");
		const programAnswer retired = test.ft({"replace", "--no-validate", "$a = 1;", "$a = 2;", "inv2.php"});
		test.check("--no-validate is no longer a recognised flag", retired.exit != 0, retired.errors);

		test.write("marked.txt", "pass x to it\n");
		const programAnswer marked = test.ft({"replace", "--", "x", "--dry", "marked.txt"});
		test.check("after -- content spelled like a flag is content", marked.exit == 0
			&& test.read("marked.txt") == "pass --dry to it\n", marked.all());

		test.write("lit.txt", "price\n");
		test.ft({"replace", "price", "$100", "lit.txt"});
		test.same("literal replace keeps $100 untouched", test.read("lit.txt"), "$100\n");
	}

	void misses(testCase& test) {
		test.write("g.php", "<?php\n\tif($x) {\n\t\treturn 1;\n\t}\n");
		const programAnswer near = test.ft({"replace", "if($xyz) {", "zz", "g.php"});
		test.check("a literal miss shows the closest line", hasInAnyCase(near.errors, "closest line"), near.errors);

		test.write("a1.txt", "current text\n");
		const programAnswer stale = test.ft({"replace", "stale text", "new", "a1.txt"});
		test.check("A: a just-modified file hints at a stale anchor", hasInAnyCase(stale.errors, "batch")
			|| hasInAnyCase(stale.errors, "modified"), stale.errors);

		test.write("rbm1.txt", "Hello World\n");
		test.write("rbm2.txt", "totally other\n");
		const programAnswer several = test.ft({"replace", "hello world", "X", "rbm1.txt", "rbm2.txt"});
		test.check("a multi-file miss names the file with the near match", several.exit == 2 && several.complains("rbm1.txt"),
			several.errors);
	}

	void validEdit(testCase& test) {
		test.write("v2.php", "<?php\n$a = 1;\n");
		const programAnswer answer = test.ft({"replace", "$a = 1;", "$a = 2;", "v2.php"});
		test.check("a valid single edit passes validation", answer.exit == 0, answer.errors);
	}

	void diffOnRequest(testCase& test) {
		test.write("dd.txt", "one\ntwo\n");
		const programAnswer quiet = test.ft({"replace", "one", "ONE", "dd.txt"});
		test.check("replace is quiet by default (no diff hunk, summary kept)", quiet.exit == 0 && !quiet.says("+ONE")
			&& quiet.says("1 replacement"), quiet.all());
		test.write("dd.txt", "one\ntwo\n");
		const programAnswer shown = test.ft({"replace", "--diff", "one", "ONE", "dd.txt"});
		test.check("replace --diff opts into the diff", shown.says("+ONE"), shown.all());
	}

	void retiredStdin(testCase& test) {
		test.write("r.txt", "a\n");
		const programAnswer answer = test.ft({"replace", "--stdin", "r.txt"}, {.input = batchPayload::replacing("a", "b")});
		test.check("replace --stdin is retired", answer.exit == 1 && hasInAnyCase(answer.errors, "batch"), answer.all());
		test.same("the retired path writes nothing", test.read("r.txt"), "a\n");
		const programAnswer help = test.ft({"help", "replace"});
		test.check("help replace no longer documents --stdin", !help.says("--stdin"), help.output);
	}

	// One command and several files, with a replacement that differs in each.
	void placeholders(testCase& test) {
		test.write("alpha.php", "<?php\n// SUITE\n");
		test.write("beta.php", "<?php\n// SUITE\n");
		const programAnswer answer = test.ft({"rereplace", "--expand", "// SUITE", "// suite: {stem} ({basename})",
			"alpha.php", "beta.php"});
		test.check("--expand substitutes per file", answer.exit == 0, answer.errors);
		const std::string alpha = test.read("alpha.php");
		test.check("the first file gets its own name", text::contains(alpha, "// suite: alpha (alpha.php)"), alpha);
		const std::string beta = test.read("beta.php");
		test.check("the second file gets its own name", text::contains(beta, "// suite: beta (beta.php)"), beta);

		// Braces in content are safe unless placeholders are asked for.
		test.write("lit.txt", "x\n");
		test.ft({"replace", "x", "keep {stem} literal", "lit.txt"});
		test.same("placeholders are literal without --expand", test.read("lit.txt"), "keep {stem} literal\n");
		test.write("unk.txt", "y\n");
		test.ft({"replace", "--expand", "y", "a {nosuch} b", "unk.txt"});
		test.same("an unknown placeholder is left intact", test.read("unk.txt"), "a {nosuch} b\n");

		test.write("one.txt", "TAG\n");
		test.write("two.txt", "TAG\n");
		const programAnswer batch = test.ft({"batch", "--expand", "one.txt", "two.txt"},
			{.input = batchPayload::replacing("TAG", "file={basename}")});
		test.check("batch --expand substitutes per file", batch.exit == 0 && test.read("one.txt") == "file=one.txt\n"
			&& test.read("two.txt") == "file=two.txt\n", batch.all());
	}

	// A file under the size that is streamed still gives an enormous diff when almost every line changes.
	void manyChanges(testCase& test) {
		constexpr int LINES = 20000;
		std::string content;
		for(int number = 1; number <= LINES; number++) content += "line " + std::to_string(number) + " status=old padding\n";
		test.write("wide.log", content);
		const programAnswer answer = test.ft({"replace", "--diff", "status=old", "status=new", "wide.log"},
			withinMegabytes(32));
		test.check("a change-heavy edit survives a small memory limit", answer.exit == 0, answer.errors);
		test.check("the edit actually landed", text::contains(test.read("wide.log"), "status=new"));
		test.check("output stays bounded, not a 20000-line diff", answer.output.size() < 20000,
			std::to_string(answer.output.size()));
		test.check("the full count is still reported", answer.says("20000 replacement"), answer.output);
		const programAnswer sampled = test.ft({"replace", "--diff", "status=new", "status\nnew", "wide.log"});
		test.check("every line of a replacement is marked in a sample",
			sampled.says("-line 1 status=new padding\n+line 1 status\n+new padding\n"), sampled.output);
	}

	// A file is read in blocks that end at a line end. A line longer than a block has none, so a match may lie on the
	// edge.
	void acrossBlocks(testCase& test) {
		test.write("chunk.txt", text::repeat("a", READ_BLOCK_BYTES - 3) + "NEEDLE" + text::repeat("b", 100) + "\n");
		const programAnswer literal = test.ft({"replace", "NEEDLE", "FOUND", "chunk.txt"}, withinMegabytes(256));
		test.check("a literal match straddling a chunk edge is found", literal.exit == 0, literal.errors);
		test.check("the straddling replacement lands", text::contains(test.read("chunk.txt"), "FOUND"));

		test.write("chunk2.txt", text::repeat("c", READ_BLOCK_BYTES / 2 - 4) + "TOKEN42" + text::repeat("d", 100) + "\n");
		const programAnswer pattern = test.ft({"rereplace", "TOKEN(\\d+)", "GOT$1", "chunk2.txt"}, withinMegabytes(256));
		test.check("a regex match straddling a chunk edge is found", pattern.exit == 0, pattern.errors);
		test.check("the straddling regex replacement lands", text::contains(test.read("chunk2.txt"), "GOT42"));

		test.write("long-line.txt", text::repeat("x", READ_BLOCK_BYTES - 12) + "ABCDEFGHIJ" + text::repeat("y", 100));
		const programAnswer answer = test.ft({"replace", "ABCDEFGHIJ", "Z", "long-line.txt"});
		test.check("replace finds a text that lies across two blocks of one long line", answer.exit == 0
			&& text::contains(test.read("long-line.txt"), "xZy"), answer.all());
	}

	const testGroup GROUP("unit", {{"replace", replaces}, {"replace with flags", flags},
		{"replace that refuses", refusals}, {"replace of long paths", longPaths},
		{"replace in a Latin-1 class file", latinClassFile}, {"replace keeps what it does not edit", whatItKeeps},
		{"replace with content like flags", contentLikeFlags}, {"replace that finds nothing", misses},
		{"replace checked for syntax", validEdit}, {"replace shows a diff on request", diffOnRequest},
		{"replace without stdin", retiredStdin}, {"replace with placeholders", placeholders},
		{"replace on every line", manyChanges}, {"replace across read blocks", acrossBlocks}});
}
