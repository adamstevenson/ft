// The notes of ft ls and ft find on what an eye misses in a long listing: names that look alike, a file with other line
// endings, and how to pick by size and age.
#include "files.h"
#include "folderCalls.h"
#include "regex.h"
#include "testCase.h"

#include <ctime>

namespace {
	void writeEach(testCase& test, const Strings& names) {
		for(const std::string& name : names) test.write(name, "x\n");
	}

	programAnswer listed(const testCase& test) {
		return folderCalls::ft(test, {"ls", test.folder()});
	}

	void endingsElsewhere(testCase& test) {
		writeEach(test, {"a.tmp", "b.tmp", "notes.tmp.md", "report.html~", "~draft.txt", "index.html", "page.tmpl"});
		const programAnswer run = listed(test);
		test.check("ls names a name holding .tmp elsewhere beside names ending in it, and ~ the same, not .tmpl", run.says(
			"note: 2 names end in .tmp and 1 holds .tmp elsewhere (notes.tmp.md); 1 name ends in ~ and 1 holds ~ elsewhere"
			" (~draft.txt): name= or regex= picks the files by the rule, in this call and in ft_rm"), run.all());
		const programAnswer found = folderCalls::ft(test, {"find", "--type", "f", test.folder()});
		test.check("find names them too", found.says("holds .tmp elsewhere (notes.tmp.md)"), found.all());
	}

	void datesElsewhere(testCase& test) {
		writeEach(test, {"invoice-2026-03-14.csv", "credit 2025-12-30.csv", "2026-04-01-totals.csv", "notes-2026-03.csv"});
		const programAnswer run = listed(test);
		test.check("ls names a name holding the digits that end other names elsewhere, and ft_mv regex= as the way to move"
			" them",
			run.says("2 names end in 0000-00-00.csv (0 for any digit) and 1 holds its digits elsewhere (2026-04-01-totals.csv)")
			&& run.says("ft_mv regex= puts the groups in the destination"), run.all());
	}

	void noLookAlike(testCase& test) {
		writeEach(test, {"a.php", "b.php", "c.js"});
		const programAnswer run = listed(test);
		test.check("a folder with no look-alike name gets no note", run.exit == 0 && !run.says("elsewhere"), run.output);
	}

	void passedOverByRule(testCase& test) {
		writeEach(test, {"invoice-2026-03-14.csv", "refund-2026-01-07.csv", "credit 2025-12-30.csv", "notes.csv"});
		const programAnswer run = folderCalls::ft(test, {"find", "--regex", R"(-\d{4}-\d{2}-\d{2}\.csv$)", test.folder()});
		test.check("find names on its verdict a file ending as its matches do that only the name rule passed over",
			text::contains(run.verdict(), "; 1 more file ends in 0000-00-00.csv (0 for any digit) as the matches do, and the"
				" name rule passed it over: credit 2025-12-30.csv"), run.all());
		test.check("and shows it under the rows of the matches", regex::matches("~\\npassed over by the name rule, though"
			R"( ending the same way:\n +2  [\d: -]+  credit 2025-12-30\.csv\n~)", run.output), run.output);
		test.check("and then gives no advice on size and age", !run.says("note: to keep only the files"), run.output);
	}

	void passedOverByCase(testCase& test) {
		writeEach(test, {"IMG_0412.jpg", "IMG_0901.jpg", "IMG_0902.png", "beach.JPG"});
		const programAnswer run = folderCalls::ft(test, {"find", "--regex", R"(\.(jpg|png)$)", test.folder()});
		test.check("find names on its verdict a file its regex passed over only for letter case",
			text::contains(run.verdict(),
				"; 1 more file matches the regex in another letter case, not counted here: beach.JPG; (?i) at the start of regex="
			" takes them"), run.all());
		test.check("a name ending in the same digits under another extension is no look-alike",
			run.exit == 0 && !run.says("elsewhere"), run.output);
		const programAnswer both = test.ft({"find", "--name", "*.jpg", "--iname", "*.jpg", test.folder()});
		test.check("find given name and iname says both must match and to drop name", both.exit == 0 && both.says(
			"; name and iname both apply, so a name must match each; drop name to match in any case"), both.output);
	}

	void lineEndings(testCase& test) {
		test.write("a.txt", "one\ntwo\n");
		test.write("b.md", "one\r\ntwo\r\n");
		test.write("c.txt", R"(Headers end with \r\n as written)" "\n");
		test.write("d.bin", std::string("\0\1\r\n", 4));
		for(const std::string command : {"ls", "find"}) {
			const programAnswer run = folderCalls::ft(test, {command, test.folder()});
			test.check(command + " names the text file whose line endings differ from the rest, binary files apart",
				run.says("note: 1 of these 3 text files has CRLF (Windows) line endings: b.md; the rest LF"), run.all());
		}
		files::removeFile("b.md");
		const programAnswer alike = listed(test);
		test.check("text files that all share one line ending get no such note", alike.exit == 0
			&& !alike.says("line endings"), alike.output);
	}

	void sizesInLs(testCase& test) {
		for(int number = 1; number <= 19; number++) {
			test.write("raw-" + std::to_string(number) + ".cr2", std::string(static_cast<std::size_t>(number) * 100, 'x'));
		}
		const programAnswer few = listed(test);
		test.check("ls of fewer files than an eye miscounts names no such call", few.exit == 0 && !few.says("over a size"),
			few.all());
		test.write("raw-20.cr2", "x");
		const programAnswer many = listed(test);
		test.check("ls of files of several sizes names ft_find size= and older= for a count by size or age", many.says(
			"note: to count the files over a size or not modified for a time, ft_find size=+<N>c"), many.all());
	}

	void sizesAndAgesInFind(testCase& test) {
		const long long now = std::time(nullptr);
		for(int number = 1; number <= 20; number++) {
			const std::string name = "r" + std::to_string(number) + ".cr2";
			test.write(name, std::string(static_cast<std::size_t>(number) * 100, 'x'));
			test.setTime(name, now - number * 20 * 86400);
		}
		const std::string byAge = "older=<N>d";
		const programAnswer all = folderCalls::ft(test, {"find", "--iname", "*.CR2", test.folder()});
		test.check("a find listing files of differing size and age names size= and older= to pick them", all.exit == 0
			&& all.says("size=+<N>c (over N bytes) and " + byAge + " (not modified in the last N days; newer= the other way)"),
			all.all());
		const programAnswer sized = folderCalls::ft(test, {"find", "--size", "+250c", test.folder()});
		test.check("a find given a size filter gets no size-and-age note", sized.exit == 0 && !sized.says(byAge),
			sized.all());
		const programAnswer one = folderCalls::ft(test, {"find", "--name", "r1.cr2", test.folder()});
		test.check("a find of a single file gets no size-and-age note", one.exit == 0 && !one.says(byAge), one.all());
	}

	const testGroup GROUP("unit", {{"names holding what others end in", endingsElsewhere},
		{"names holding the dates others end in", datesElsewhere}, {"names with no look-alike", noLookAlike},
		{"files a name rule passed over", passedOverByRule}, {"files passed over by letter case", passedOverByCase},
		{"line endings in listings", lineEndings}, {"sizes in ls", sizesInLs},
		{"sizes and ages in find", sizesAndAgesInFind}});
}
