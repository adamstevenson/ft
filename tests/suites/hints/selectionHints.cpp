// Files selected by a rule on their names: what the rule left, what it renamed, and a regex that cannot be as meant.
#include "files.h"
#include "testCase.h"

namespace {
	void doubledBackslashes(testCase& test) {
		test.write("media/2025/beach.jpg", std::string(5000, 'a'));
		test.write("media/2025/cover.png", std::string(5000, 'b'));
		test.write("media/2025/notes.txt", "notes");
		const programAnswer found = test.ft({"find", "--regex", R"(\\.(jpg|png)$)", "media"});
		test.check("find reads a name regex with doubled backslashes as one when it matched nothing, and says so",
			found.exit == 0 && text::startsWith(found.output, "2 files")
				&& text::contains(found.verdict(), R"( (read \\. as \.: the pattern had doubled backslashes))"), found.all());
		const programAnswer none = test.ft({"find", "--regex", R"(\\.(gif)$)", "media"});
		test.check("find says the doubled regex read as one matched nothing either", none.exit == 2
			&& none.says(R"(; read with \. for \\. it matches nothing either)"), none.all());
		const programAnswer meant = test.ft({"find", "--regex", R"(\.(jpg|png)$)", "media"});
		test.check("find with a regex as meant says nothing about backslashes", meant.exit == 0
			&& text::startsWith(meant.output, "2 files") && !meant.says("doubled"), meant.all());
		const programAnswer listed = test.ft({"ls", "-r", "--regex", R"(\\.(jpg|png)$)", "media"});
		test.check("ls reads a doubled name regex as one when it listed nothing", listed.exit == 0
			&& listed.says("beach.jpg") && text::contains(listed.verdict(), "the pattern had doubled backslashes"),
			listed.all());
	}

	// inbox/ with dated and undated files.
	void writeInbox(testCase& test) {
		for(const std::string name : {"invoice-2025-11-18.csv", "receipt-2025-12-02.csv", "invoice 2026-01-22.csv",
			"2026-04-01-totals.csv", "notes.txt"}) {
			test.write("inbox/" + name, "a,b\n");
		}
	}

	void movedByRule(testCase& test) {
		writeInbox(test);
		const programAnswer moved = test.ft({"mv", "--regex", R"(.*-(\d{4})-(\d{2})-\d{2}\.csv$)", "inbox",
			"ledger/{1}/{2}/"});
		test.check("mv by rule names the files it left in the folder, those sharing the rule's literal first", moved.exit == 0
			&& files::isFile("ledger/2025/11/invoice-2025-11-18.csv") && text::isOneOf("left in inbox/: 2026-04-01-totals.csv, "
				"invoice 2026-01-22.csv, notes.txt (3 files the rule did not select)", moved.notes()), moved.all());
		test.check("mv by rule that keeps each name says nothing of renaming", !moved.says("renamed"), moved.output);
		test.check("mv by rule names on its own a file left behind that ends like all it moved", text::isOneOf(
			"left behind though ending like every file selected (9999-99-99.csv, 9 for any digit): invoice 2026-01-22.csv; "
			"if the task means these too, widen the rule", moved.notes()), moved.output);
	}

	void deletedByRule(testCase& test) {
		writeInbox(test);
		const programAnswer some = test.ft({"rm", "--name", "*.txt", "inbox"});
		test.check("rm by name names what it left as well", some.exit == 0 && text::isOneOf(
			"left in inbox/: 2026-04-01-totals.csv, invoice 2026-01-22.csv, invoice-2025-11-18.csv, receipt-2025-12-02.csv "
			"(4 files the rule did not select)", some.notes()), some.all());
		const programAnswer rest = test.ft({"rm", "--name", "*.csv", "inbox"});
		test.check("files selected whose names end alike in no long number say nothing of a likeness",
			!rest.says("ending like"), rest.output);
		test.check("rm by rule that took every file leaves no note of what it left", rest.exit == 0 && !rest.says("left in"),
			rest.all());
	}

	void regexOnPaths(testCase& test) {
		const std::string namesOnly = "; the regex is tested on each file's name, not its path";
		writeInbox(test);
		const programAnswer moved = test.ft({"mv", "--regex", R"(^.*/([0-9]{4})-([0-9]{2})-[0-9]{2}\.csv$)", "inbox",
			"ledger/{1}/"});
		test.check("mv whose regex holds a slash and selected nothing says the regex is tested on names", moved.exit == 2
			&& text::contains(moved.verdict(), namesOnly), moved.all());
		const programAnswer found = test.ft({"find", "--regex", R"(inbox/.*\.csv$)", "."});
		test.check("find whose regex holds a slash and found nothing says the same", found.exit == 2 && found.says(namesOnly),
			found.all());
		const programAnswer plain = test.ft({"find", "--regex", R"(\.xlsx$)", "."});
		test.check("find whose regex holds no slash says nothing of paths", plain.exit == 2 && !plain.says("not its path"),
			plain.all());
	}

	void renamedByTemplate(testCase& test) {
		writeInbox(test);
		const programAnswer moved = test.ft({"mv", "--regex", R"((\d{4})-(\d{2})-\d{2}\.csv$)", "inbox",
			"ledger/{1}/{2}/{0}"});
		test.check("mv whose to template renames the files says so once, with the first, and how to keep names",
			moved.exit == 0 && files::isFile("ledger/2025/11/2025-11-18.csv") && text::isOneOf(
				"3 files were renamed (inbox/invoice 2026-01-22.csv -> ledger/2026/01/2026-01-22.csv); {0} is the regex's whole "
				"match, not the file name; a to ending in / keeps each name", moved.notes()), moved.all());
	}

	const testGroup GROUP("hints", {{"a regex with doubled backslashes", doubledBackslashes},
		{"moves by a rule", movedByRule}, {"deletes by a rule", deletedByRule}, {"a regex meant for paths", regexOnPaths},
		{"names from a template", renamedByTemplate}});
}
