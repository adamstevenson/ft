// Files searched, listed and shown: any charset, no match or entry lost or counted twice, and what was left out
// is named.
#include "encoding.h"
#include "regex.h"
#include "testCase.h"

namespace {
	// grep reads what show reads, and skips binaries by name.
	void searchedCharsets(testCase& test) {
		const std::string zeroWidthSpace = "\u200B";
		test.write("utf16.txt", "\xFF\xFE"
			+ encoding::converted("one\ntwo\nthree" + zeroWidthSpace + "x\n", "UTF-16LE", "UTF-8").value_or(""));
		test.write("utf8.txt", "plain\n");
		test.write("bin.dat", std::string("a\0b two\n", 8));
		const programAnswer found = test.ft({"grep", zeroWidthSpace, "utf16.txt", "utf8.txt"});
		test.check("grep finds a zero-width space in a UTF-16 file by its line",
			found.exit == 0 && found.says("utf16.txt:3:"), found.all());
		const programAnswer mixed = test.ft({"grep", "plain", "bin.dat", "utf8.txt"});
		test.check("grep over [binary, text] still greps the text and names the binary as not searched", mixed.exit == 0
			&& mixed.says("utf8.txt") && mixed.says("\n1:plain") && mixed.says("bin.dat (binary)"), mixed.all());
	}

	void latinText(testCase& test) {
		test.write("names.txt", "caf\xE9 one\nfr\xE8re two\n\xC9" "cole three\n");
		const programAnswer shown = test.ft({"show", "names.txt"});
		test.check("show of a Latin-1 file prints é, è and É as three characters and says it decoded them", shown.exit == 0
			&& shown.says("decoded from ISO-8859-1") && shown.says("1:café one\n2:frère two\n3:École three\n")
			&& !shown.says("\uFFFD"), shown.all());
		const programAnswer found = test.ft({"grep", "é", "names.txt"});
		test.check("grep for a UTF-8 é in a Latin-1 file finds only the line with the byte 0xE9", found.exit == 0
			&& text::startsWith(found.output, "1 matching line") && found.says("\n1:café one")
			&& found.says("decoded from ISO-8859-1"), found.all());
		test.write("people.csv", "name,city\nAndr\xE9,Montr\xE9" "al\n");
		const programAnswer table = test.ft({"table", "people.csv"});
		test.check("table of a Latin-1 CSV shows its values decoded and says so", table.exit == 0 && table.says("Montréal")
			&& table.says("decoded from ISO-8859-1"), table.all());
	}

	void latinEdits(testCase& test) {
		const std::string edited = "caf\xE9 one\nfr\xE8re deux\n\xC9" "cole three\n";
		test.write("names.txt", "caf\xE9 one\nfr\xE8re two\n\xC9" "cole three\n");
		const programAnswer kept = test.ft({"batch", "names.txt"},
			{.input = "@@ft-latin-edit-01@@ replace\nfrère two\n@@ft-latin-edit-01@@ with\nfrère deux\n"});
		test.check("batch with a UTF-8 anchor edits a Latin-1 file and writes the result back in Latin-1", kept.exit == 0
			&& test.read("names.txt") == edited && kept.says("kept ISO-8859-1"), kept.all());
		const programAnswer refused = test.ft({"batch", "names.txt"},
			{.input = "@@ft-latin-edit-01@@ replace\ncafé one\n@@ft-latin-edit-01@@ with\ncafé 5 €\n"});
		test.check("batch refuses text a Latin-1 file has no byte for, naming it, and writes nothing", refused.exit != 0
			&& refused.complains("has no byte for €") && test.read("names.txt") == edited, refused.all());
	}

	void namesByPattern(testCase& test) {
		const std::string dated = "\\d{4}-\\d{2}-\\d{2}\\.csv$";
		for(const std::string name : {"d/2026-01-02.csv", "d/notes.csv", "d/deep/2026-03-04.csv"}) test.write(name, "x");
		const programAnswer found = test.ft({"find", "--regex", dated, "--depth", "1", "d"});
		test.check("find regex with depth 1 matches dated names in the folder itself only", found.exit == 0
			&& found.says("d/2026-01-02.csv") && !found.says("notes.csv") && !found.says("deep/2026-03-04.csv"), found.all());
		const programAnswer listed = test.ft({"ls", "--regex", dated, "--depth", "2", "d"});
		test.check("ls regex with depth 2 walks one folder down", listed.exit == 0
			&& text::startsWith(listed.output, "2 files") && listed.says("d/deep/2026-03-04.csv"), listed.all());
		const programAnswer refused = test.ft({"ls", "--regex", "(", "d"});
		test.check("ls refuses a regex that does not compile", refused.exit == 1 && refused.complains("bad pattern"),
			refused.errors);
	}

	void listings(testCase& test) {
		const std::string nowhere = test.pathOf("nowhere.txt");
		test.makeLink(nowhere, "gone.lnk");
		const programAnswer shown = test.ft({"show", "gone.lnk"});
		test.check("show of a broken symlink names it and its target", shown.exit == 1
			&& shown.complains("gone.lnk is a broken symlink to " + nowhere), shown.errors);
		const programAnswer broken = test.ft({"ls", "gone.lnk"});
		test.check("ls of a broken symlink lists it as broken", broken.exit == 0 && broken.says("nowhere.txt (broken)"),
			broken.all());
		test.write("d/one.txt", "x\n");
		const programAnswer listed = test.ft({"ls", "d", "d/", "d/one.txt"});
		test.check("ls of overlapping paths lists each entry once", listed.exit == 0
			&& text::countOf(listed.output, "one.txt") == 1, listed.all());
	}

	void wordsAndSpans(testCase& test) {
		test.write("f.php", "<?php\nfunction load(\n\t$path,\n\t$mode\n) {\n\treturn 1;\n}\nload_more();\nunload();\n");
		const programAnswer word = test.ft({"grep", "-w", "load", "f.php"});
		test.check("grep word=true matches the whole word only", word.exit == 0
			&& text::startsWith(word.output, "1 matching line"), word.all());
		const programAnswer span = test.ft({"grep", "--multiline", "load\\(\\n[^)]*\\)", "f.php"});
		test.check("grep multiline prints a match over the lines it spans", span.exit == 0
			&& span.says("\n2:function load(") && span.says("\n5-) {"), span.all());
		const programAnswer outline = test.ft({"outline", "f.php"});
		test.check("outline joins a function header that spans lines", outline.says("2: function load($path, $mode) {"),
			outline.all());
	}

	void awaitedFile(testCase& test) {
		test.write("done.txt", "exit code: 0\n\n");
		const programAnswer small = test.ft({"wait", "--file", "done.txt", "--timeout", "1"});
		test.check("wait for a 14-byte file prints its content under the verdict", small.exit == 0
			&& small.says("(14 bytes)") && small.says("\nexit code: 0\n"), small.all());
		test.write("done.txt", text::repeat("filler\n", 200));
		const programAnswer large = test.ft({"wait", "--file", "done.txt", "--timeout", "1"});
		test.check("wait for a file over 1KB prints only the verdict", large.exit == 0 && !large.says("filler"), large.all());
	}

	// 395 requests, of which every fifth is a 404 and every 79th a 500.
	std::string accessLog() {
		std::string log;
		for(int index = 0; index < 395; index++) {
			std::string status = "200";
			if(index % 5 == 0) status = "404";
			if(index % 79 == 0) status = "500";
			const std::string number = std::to_string(index);
			log += "10.0.0." + number + " - - \"GET /p" + number + " HTTP/1.1\" " + status + " 512\n";
		}
		return log + "no status here\n";
	}

	void capturedValues(testCase& test) {
		const std::string statusGroup = "\" (\\d{3}) ";
		const std::string tally = "\ngroup 1 over 395 matching lines: 200 ×312, 404 ×78, 500 ×5\n";
		test.write("access.log", accessLog());
		const programAnswer lines = test.ft({"grep", statusGroup, "access.log"});
		test.check("grep with 395 matches and a capture group prints the tally of the captured values, then one page of "
			"lines",
			lines.exit == 0 && text::startsWith(lines.output, "395 matching lines") && lines.says(tally)
				&& regex::count("~^\\d+:~m", lines.output) == 20 && lines.says("offset=20"), lines.all());
		const programAnswer ungrouped = test.ft({"grep", "\" 500 ", "access.log"});
		test.check("grep without a capture group prints no tally", ungrouped.exit == 0 && !ungrouped.says("group 1"),
			ungrouped.output);
		const programAnswer only = test.ft({"grep", "-o", statusGroup, "access.log"});
		test.check("grep -o with a capture group and many matches prints the tally too", only.exit == 0 && only.says(tally),
			only.all());
		const programAnswer counted = test.ft({"grep", "-c", statusGroup, "access.log"});
		test.check("grep -c with a capture group prints no tally", counted.exit == 0 && !counted.says("group 1"),
			counted.output);
	}

	void cappedSearch(testCase& test) {
		const std::vector<std::pair<std::string, int>> requests = {
			{"web-1.log", 150}, {"web-2.log", 120}, {"web-3.log", 125}};
		for(const auto& [name, count] : requests) {
			test.write(name, text::repeat("\"GET /api/search HTTP/1.1\" 200\n", count));
		}
		const programAnswer capped = test.ft({"grep", "-o", "\"GET ([^ ?]+)", "web-1.log", "web-2.log", "web-3.log"});
		test.check("a capped grep over three files gives the true total and the split per file", capped.exit == 0
			&& text::startsWith(capped.output, "395 matching lines in 3 of 3 files (web-1.log 150, web-3.log 125,"
				" web-2.log 120); showing the first "), capped.all());
		const programAnswer paged = test.ft({"grep", "--limit", "10", "--offset", "10", "GET", "web-1.log"});
		test.check("a paged grep names the lines it shows and the offset of the next page", paged.exit == 0
			&& text::startsWith(paged.output, "150 matching lines in web-1.log; showing 11-20")
			&& paged.says("offset=20 shows the next page"), paged.all());
	}

	const testGroup GROUP("defects", {{"charsets in a search", searchedCharsets}, {"Latin-1 text", latinText},
		{"edits of Latin-1 text", latinEdits}, {"names by a pattern", namesByPattern}, {"listings", listings},
		{"words and spans", wordsAndSpans}, {"a file waited for", awaitedFile}, {"captured values", capturedValues},
		{"a capped search", cappedSearch}});
}
