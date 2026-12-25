// --records of the commands that read files and text: show, ls, stats, tally, outline, def, index, wait and time.
#include "recordMode.h"
#include "regex.h"
#include "wallClock.h"

namespace {
	void writeRows(testCase& test) {
		test.write("rows.txt", "a1\nb2\na3\na4\n");
	}

	void writeCode(testCase& test) {
		test.write("code.php", "<?php\nclass Cart {\n\tfunction total() {\n\t\treturn 3;\n\t}\n}\n");
	}

	void show(testCase& test) {
		writeRows(test);
		writeCode(test);
		const recordedCall whole = recordedCall::besideText(test, {"show", test.pathOf("rows.txt")});
		test.check("show --records: the text is unchanged, data is the lines without numbers, files the file",
			whole.isSameText && whole.data == "a1\nb2\na3\na4\n"
			&& whole.files == Strings{test.pathOf("rows.txt")}, whole.printed);
		const recordedCall range = recordedCall::besideText(test, {"show", "rows.txt", "2", "3"});
		test.check("show --records of a range is those lines alone", range.isSameText && range.data == "b2\na3\n",
			range.printed);
		const recordedCall clipped = recordedCall::besideText(test, {"show", "--clip", "1", "rows.txt"});
		test.check("show --records with clip hands on each line cut, without the cut marker", clipped.isSameText
			&& clipped.data == "a\nb\na\na\n" && text::contains(clipped.output, "… [+"), clipped.printed);
		const recordedCall bytes = recordedCall::besideText(test, {"show", "--bytes", "4", "rows.txt"});
		test.check("show --records of a byte range is those bytes", bytes.isSameText && bytes.data == "a1\nb\n",
			bytes.printed);
		const recordedCall block = recordedCall::besideText(test, {"show", "--around", "/return/", "code.php"});
		test.check("show --records of a block is its lines", block.isSameText
			&& block.data == "\tfunction total() {\n\t\treturn 3;\n\t}\n", block.printed);
	}

	// A classic offset / hex / ASCII dump.
	void showHex(testCase& test) {
		writeRows(test);
		const std::string row = "00000000  61 31 0a 62 32 0a 61 33  0a 61 34 0a              |a1.b2.a3.a4.|\n";
		const recordedCall whole = recordedCall::besideText(test, {"show", "--hex", test.pathOf("rows.txt")});
		test.check("show --hex dumps the file 16 bytes a row: offset, hex in two groups of 8, ASCII with dots",
			whole.exit == 0 && whole.isSameText && text::contains(whole.output, row), whole.output);
		test.check("show --hex data is the dump rows alone", whole.data == row
			&& whole.files == Strings{test.pathOf("rows.txt")}, whole.printed);
		const programAnswer range = test.ft({"show", "--hex", "--bytes", "4-6", "rows.txt"});
		test.check("show --hex with bytes dumps that range at its real offset", range.says("00000003  62 32 0a ")
			&& range.says("|b2.|") && !range.says("61 31"), range.output);
		test.write("big.bin", text::repeat(std::string_view("\0\xff", 2), 5000));
		const recordedCall big = recordedCall::of(test, {"show", "--hex", "big.bin"});
		test.check("show --hex clips a big file and says how to see more, as a note", text::countOf(big.data, "\n") == 256
			&& big.notes.size() == 1 && text::contains(big.notes[0], "5904 more bytes") && text::contains(big.notes[0], "4097-")
			&& text::contains(big.output, "|......."), text::join(" | ", big.notes));
	}

	void ls(testCase& test) {
		constexpr long long EPOCH = 1733670000;
		test.write("tree/one.txt", "1\n");
		test.write("tree/three.txt", "333\n");
		test.makeFolder("tree/sub");
		test.setTime("tree/one.txt", EPOCH);
		const recordedCall listed = recordedCall::besideText(test, {"--relative-to", test.folder(), "ls",
			test.pathOf("tree")});
		test.check("ls --records: data is path, raw bytes and ISO time per entry, files the files listed", listed.isSameText
			&& text::startsWith(listed.data, "tree/one.txt\t2\t" + wallClock::format("c", EPOCH) + "\n")
			&& text::contains(listed.data, "tree/three.txt\t4\t") && text::contains(listed.data, "tree/sub/\t-\t")
			&& listed.files == Strings{test.pathOf("tree/one.txt"), test.pathOf("tree/three.txt")}, listed.printed);
		test.check("ls --records keeps the totals line out of the data", !text::contains(listed.data, "files")
			&& text::startsWith(listed.verdict, "2 files, 1 dir"), listed.printed);
		const recordedCall capped = recordedCall::besideText(test, {"ls", "--limit", "1", "tree"});
		test.check("ls --records puts the \"more\" line in notes", text::countOf(capped.data, "\n") == 1
			&& capped.notes.size() == 1 && text::contains(capped.notes[0], "2 more"), capped.printed);
	}

	void counts(testCase& test) {
		writeRows(test);
		const recordedCall stats = recordedCall::besideText(test, {"stats", "--stats", "count,sum,mean", "rows.txt"});
		test.check("stats --records: data is name TAB value per statistic, not the numbers-from-lines header",
			stats.isSameText && stats.data == "count\t4\nsum\t10\nmean\t2.5\n", stats.printed);
		const recordedCall tally = recordedCall::besideText(test, {"tally", "--pattern", "^(\\w)", "rows.txt"});
		test.check("tally --records: data is count TAB value, without the header line", tally.isSameText
			&& tally.data == "3\ta\n1\tb\n", tally.printed);
		const recordedCall capped = recordedCall::besideText(test, {"tally", "--limit", "1", "rows.txt"});
		test.check("tally --records puts the \"more\" line in notes", text::countOf(capped.data, "\n") == 1
			&& capped.notes.size() == 1, capped.printed);
	}

	void declarations(testCase& test) {
		writeCode(test);
		const recordedCall outline = recordedCall::besideText(test, {"outline", test.pathOf("code.php")});
		test.check("outline --records: data is the declaration lines, files the file", outline.isSameText
			&& outline.data == "2\tclass Cart {\n3\tfunction total() {\n" && outline.files == Strings{test.pathOf("code.php")},
			outline.printed);
		const recordedCall def = recordedCall::besideText(test, {"def", "total", test.pathOf("code.php")});
		test.check("def --records: data is the body lines, files the file", def.isSameText
			&& def.data == "\tfunction total() {\n\t\treturn 3;\n\t}\n" && def.files == Strings{test.pathOf("code.php")},
			def.printed);
		test.write("code/a.php", "<?php\nfunction alpha() {\n}\n");
		const recordedCall index = recordedCall::besideText(test, {"index", test.pathOf("code")});
		test.check("index --records: data is path:line TAB declaration, files each file, no totals", index.isSameText
			&& index.data == "a.php:2\tfunction alpha() {\n" && index.files == Strings{test.pathOf("code/a.php")},
			index.printed);
	}

	void wait(testCase& test) {
		writeRows(test);
		const recordedCall met = recordedCall::of(test, {"wait", "--file", "rows.txt"});
		test.check("wait --records: data is the outcome, seconds and what happened", met.exit == 0
			&& regex::matches("~^met\\t\\d+(\\.\\d+)?\\t.*rows\\.txt already exists~", met.data), met.printed);
		const recordedCall late = recordedCall::of(test, {"wait", "--gone", "rows.txt", "--timeout", "0.1"});
		test.check("wait --records of a timeout says so in the data", late.exit == 2
			&& text::startsWith(late.data, "timed out\t0.1\t"), late.printed);
	}

	void time(testCase& test) {
		const recordedCall zones = recordedCall::besideText(test, {"time", "--at", "1733670000", "America/New_York"});
		test.check("time --records: data is zone TAB ISO time, one per zone, without the epoch and distance lines",
			zones.isSameText && text::startsWith(zones.data, "UTC\t2024-12-08T15:00:00+00:00\n")
			&& text::contains(zones.data, "America/New_York\t2024-12-08T10:00:00-05:00\n")
			&& !text::contains(zones.data, "epoch"), zones.printed);
		test.check("time --records puts how the time was read in notes", zones.notes.size() == 1
			&& text::contains(zones.notes[0], "epoch seconds"), zones.printed);
		const recordedCall span = recordedCall::besideText(test, {"time", "--at", "2026-12-08 10:00", "--to",
			"2026-12-08 11:30"});
		test.check("time --records of a span is its seconds", span.isSameText && span.data == "5400\n", span.printed);
	}

	const testGroup GROUP("unit", {{"records of show", show}, {"show hex", showHex}, {"records of ls", ls},
		{"records of stats and tally", counts}, {"records of declarations", declarations}, {"records of wait", wait},
		{"records of time", time}});
}
