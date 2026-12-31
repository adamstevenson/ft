// What ft_show says of each of several reads: the notes on every file, the entry of the call that failed, and each file
// once.
#include "basedCalls.h"

namespace {
	using basedCalls::callInBase;
	using basedCalls::parameters;
	using reply = mcpClient::reply;

	Json file(const std::string& name) {
		return Json::object({{"file", name}});
	}

	reply shown(parameters given) {
		return callInBase("ft_show", given);
	}

	void writeFiles(testCase& test) {
		test.write("one.txt", "text of one\n");
		test.write("two.txt", "text of two\n");
		test.write("a.bin", "text of a\n");
		test.write("blob.bin", std::string("a\0b\0c", 5));
	}

	void alikeNotes(testCase& test) {
		test.write("first.txt", "price\u00A0" "10\n");
		test.write("second.txt", "count\u00A0" "20\n");
		const std::string note = ": hidden characters: U+00A0 NO-BREAK SPACE at 1:6";
		reply run = shown({{"files", Json::list({"first.txt", "second.txt"})}});
		test.check("a note that two files give in the same words is said of each", !run.isError
			&& run.says("note: first.txt" + note) && run.says("note: second.txt" + note), run.text);
		run = shown({{"reads", Json::list({file("first.txt"), file("second.txt"), file("first.txt")})}});
		test.check("in reads too, and once of a file read twice", !run.isError
			&& text::countOf(run.text, "note: first.txt" + note) == 1 && run.says("note: second.txt" + note), run.text);
	}

	void notesOnALog(testCase& test) {
		test.write("logs/app.log", "2026-12-02T03:00:00Z ERROR new\n");
		test.write("logs/app.log.1", "2026-12-01T03:00:00Z ERROR older\n");
		test.write("logs/app.log.2", "2026-11-30T03:00:00Z ERROR oldest\n");
		const reply run = shown({{"files", Json::list({"logs/app.log", "logs/app.log.1"})}});
		test.check("a note on the log that two files belong to is said once", !run.isError
			&& text::countOf(run.text, "older rotations of app.log not shown") == 1
			&& text::countOf(run.text, "the earliest ERROR in these 2 files is") == 1, run.text);
	}

	// Notes are never cut, so those said of each file count for how many files fit.
	void alikeNotesThatFit(testCase& test) {
		constexpr int FILES = 400;
		constexpr std::size_t MOST_BYTES = 41000;
		Strings names;
		for(int number = 1; number <= FILES; number++) {
			names.push_back("file" + std::to_string(number) + ".txt");
			test.write(names.back(), "a\u00A0b\u200Bc\u200Cd\u200De\u2060f\u202Eg\n");
		}
		const reply run = shown({{"files", names}});
		test.check("many files with the same note fit in one answer", !run.isError && run.says("hidden characters: ")
			&& run.says(" of 400 reads fit in one answer") && run.text.size() <= MOST_BYTES,
			std::to_string(run.text.size()) + " bytes: " + run.text.substr(0, 1000));
	}

	void failedReads(testCase& test) {
		writeFiles(test);
		reply run = shown({{"file", "one.txt"}, {"reads", Json::list({file("missing.txt"), file("two.txt")})}});
		test.check("a failed read keeps its place in reads when file stands beside them", !run.isError
			&& run.says("3 reads, 1 could not be read") && run.says("\nreads[0]: ft: no such file"), run.text);
		run = shown({{"reads", Json::list({file("*.txt"), file("missing.txt")})}});
		test.check("and when a glob comes before it",
			!run.isError && run.says("\nreads[1]: ft: no such file"), run.text);
		run = shown({{"reads", Json::list({file("one.txt"), file("*.bin")})}});
		test.check("a failed file of a glob is named beside the read", !run.isError && run.says("text of a")
			&& run.says("\nreads[1]: blob.bin: ft: refusing binary file"), run.text);
	}

	void failedFilesBesideReads(testCase& test) {
		writeFiles(test);
		const Json reads = Json::list({file("one.txt")});
		reply run = shown({{"file", "missing.txt"}, {"reads", reads}});
		test.check("a failed file beside reads is named file",
			!run.isError && run.says("\nfile: ft: no such file"), run.text);
		run = shown({{"files", Json::list({"two.txt", "missing.txt"})}, {"reads", reads}});
		test.check("and one of files by its place there",
			!run.isError && run.says("\nfiles[1]: ft: no such file"), run.text);
		run = shown({{"file", "a.bin"}, {"files", Json::list({"two.txt", "missing.txt"})}, {"reads", reads}});
		test.check("with file beside both as well", !run.isError && text::startsWith(run.text, "4 reads")
			&& run.says("\nfiles[1]: ft: no such file"), run.text);
	}

	void failedFiles(testCase& test) {
		writeFiles(test);
		reply run = shown({{"files", Json::list({"*.txt", "missing.txt"})}});
		test.check("a failed file keeps its place in files after a glob",
			!run.isError && run.says("\nfiles[1]: ft: no such file"), run.text);
		run = shown({{"files", Json::list({"*.bin", "one.txt"})}, {"filter", "text|refusing"}});
		test.check("a failed file of a glob does not stand under the name of another", !run.isError
			&& run.says("\nfiles[0]: blob.bin: ft: refusing binary file") && run.says("\na.bin: 1:text of a"), run.text);
	}

	void namedAndMatched(testCase& test) {
		writeFiles(test);
		reply run = shown({{"files", Json::list({"two.txt", "*.txt"})}});
		test.check("a file named by itself and matched by a glob is shown once, where it is named first", !run.isError
			&& text::startsWith(run.text, "2 reads") && text::countOf(run.text, "text of two") == 1
			&& run.text.find("text of two") < run.text.find("text of one"), run.text);
		run = shown({{"files", Json::list({"one.txt", "one.txt", "missing.txt"})}});
		test.check("the files after one named twice keep their places", !run.isError
			&& text::startsWith(run.text, "2 reads") && run.says("\nfiles[2]: ft: no such file"), run.text);
	}

	const testGroup GROUP("mcp", {{"alike notes on several files", alikeNotes}, {"notes on a log read", notesOnALog},
		{"alike notes that fit", alikeNotesThatFit}, {"failed reads by their place", failedReads},
		{"failed files beside reads", failedFilesBesideReads}, {"failed files by their place", failedFiles},
		{"a file named and matched", namedAndMatched}});
}
