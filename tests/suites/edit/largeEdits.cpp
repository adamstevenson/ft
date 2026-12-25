// Edits of large files: what a signal leaves of one, and time that must not grow with the square of the edits.
#include "editChecks.h"
#include "files.h"
#include "testEnvironment.h"

#include <csignal>

using namespace editChecks;

namespace {
	// Too long to show whole when it is not what it should be.
	void holds(testCase& test, const std::string& label, const std::string& name, const std::string& expected) {
		const std::string content = test.read(name);
		test.check(label, content == expected, content);
	}

	void ended(testCase& test) {
		test.write("slow/large.txt", text::repeat("line\n", 3000000));
		startedProgram edit({builtPrograms::path("ft"), "rereplace", "l(?=ine)", "L", "slow/large.txt"});
		test.check("a large edit has its temporary file beside the target",
			waitFor([]() { return files::matching("slow/.ft-*").size() == 1; }));
		edit.signal(SIGTERM);
		edit.ending();
		test.same("SIGTERM leaves none", files::matching("slow/.ft-*"), Strings{});
	}

	void accents(testCase& test) {
		test.write("accents.txt", text::repeat("some é text\n", 80000));
		const programAnswer answer = test.ft({"rereplace", "-s", "-i", "É", "E", "accents.txt"});
		test.same("a pattern in UTF-8 over 80,000 lines", answer.exit, 0);
		test.inTime("takes no time by the square of the matches", answer, 3);
	}

	void movedFiles(testCase& test) {
		Strings command = {"mv"};
		for(int number = 0; number < 1500; number++) {
			command.push_back("moving/file" + std::to_string(number));
			test.write(command.back(), "");
		}
		test.makeFolder("moved");
		command.push_back("moved");
		const programAnswer answer = test.ft(command);
		test.same("mv takes 1,500 files", answer.exit, 0);
		test.inTime("without a git for each", answer, 0.7);
	}

	void manyEdits(testCase& test) {
		std::string content;
		sections commands;
		for(int number = 0; number < 3000; number++) {
			const std::string digits = std::to_string(number);
			content += "line number " + digits + "; and more text to make the line as long as one of a program is\n";
			commands.push_back({"replace", "line number " + digits + ";"});
			commands.push_back({"with", "changed " + digits + ";"});
		}
		test.inTime("does not copy the whole text for each of 3,000 edits", runBatch(test, content, commands), 3);
		holds(test, "and makes them all", "batched.txt", text::replace("line number", "changed", content));
	}

	void oneLongLine(testCase& test) {
		const programAnswer broken = runReplace(test, text::repeat("call();", 400000), {"replace", ";", ";\n"});
		holds(test, "a file of one line is broken into 400,000", "replaced.txt", text::repeat("call();\n", 400000));
		test.inTime("without a look at the whole line for each", broken, 3);

		const programAnswer windowed = runReplace(test, text::repeat("call();", 200000) + "\nend\n",
			{"rereplace", "--window", "2", ";c", ";\nc"});
		holds(test, "a window over one line of 200,000 matches takes them all", "replaced.txt",
			text::repeat("call();\n", 200000) + "end\n");
		test.inTime("without that look either", windowed, 3);
	}

	std::string manyFunctions() {
		std::string functions;
		for(int number = 0; number < 40000; number++) {
			const std::string digits = std::to_string(number);
			functions += "function name" + digits + "(a) {\n\tif(a > 1) return a;\n\treturn " + digits + ";\n}\n\n";
		}
		return functions;
	}

	void manyMatches(testCase& test) {
		const std::string functions = manyFunctions();
		const programAnswer all = runBatch(test, functions, {{"replace all", ") {"}, {"with", "){"}});
		holds(test, "40,000 matches of one command are replaced", "batched.txt", text::replace(") {", "){", functions));
		test.inTime("without a pass over the file for each", all, 5);
	}

	void oneOfMany(testCase& test) {
		test.write("many.js", manyFunctions());
		const programAnswer one = test.ft({"batch", "--allow-invalid", "many.js"},
			{.input = batchOf({{"replace", "return 777;"}, {"with", "return 778;"}})});
		test.answers("one of 40,000 functions is edited", one, 0, "1 edit");
		test.inTime("without comparing each with each", one, 1.5);
	}

	void longAnchor(testCase& test) {
		std::string anchor = text::repeat("abcdefghij klmnopqrs ", 200);
		anchor.replace(2000, 2, "XY");
		const programAnswer answer = runBatch(test,
			text::repeat("a line of some 60 bytes that is unlike the anchor given it, ", 10000) + "\n",
			{{"replace", anchor}, {"with", "x"}});
		test.answers("a long anchor with a wrong letter is refused", answer, 2, "not found");
		test.inTime("without a second spent on what is like it", answer, 1);
	}

	std::string functionsNamed(const std::string& name, int count) {
		std::string functions;
		for(int number = 0; number < count; number++) {
			const std::string digits = std::to_string(number);
			functions += "function " + name + digits + "(a) {\n\treturn a + " + digits + ";\n}\n\n";
		}
		return functions;
	}

	void renamedFunctions(testCase& test) {
		constexpr int COUNT = 400;
		test.write("names.js", functionsNamed("getValue", COUNT));
		const std::string renamed = functionsNamed("fetchValue", COUNT) + "function added() {\n}";
		const programAnswer answer = test.ft({"batch", "--dry", "names.js"},
			{.input = batchOf({{"replace L1-" + std::to_string(COUNT * 4), renamed}})});
		test.answers("one function added among 400 renamed is named", answer, 0, "added added() at L1601");
		test.inTime("without a pass over the file for each pair", answer, 1);
	}

	void addedFunctions(testCase& test) {
		test.write("added.js", "x\n");
		const programAnswer answer = test.ft({"batch", "--dry", "--allow-invalid", "added.js"},
			{.input = batchOf({{"replace L1", functionsNamed("getValue", 30000)}})});
		test.answers("the first of 30,000 functions added are named", answer, 0, "added getValue4() at L17; 29995 more");
		test.inTime("without a pass over all of them for each", answer, 1.5);
	}

	void manyInOneLine(testCase& test) {
		const programAnswer answer = runBatch(test, text::repeat("foo(abcdefghijklmno);", 100000) + "\n",
			{{"replace all", "foo("}, {"with", "bar("}});
		test.answers("100,000 matches in one line are replaced", answer, 0, "100000 edit(s)");
		test.inTime("without a look at the rest of the line for each", answer, 2);
	}

	void longLines(testCase& test) {
		const std::string line = text::repeat("a", 60000);
		const programAnswer answer = runBatch(test, line + "X\n", {{"replace @1", line + "Y"}, {"with", "z"}});
		test.answers("an anchor of 60,000 characters is compared with the line it was meant for", answer, 2,
			"first difference at character 60001");
		test.check("in few words", answer.all().size() < 2000, std::to_string(answer.all().size()) + " bytes");
		test.inTime("and in little time", answer, 3);
	}

	void windowOfWholeFile(testCase& test) {
		const std::string lines = text::repeat("a line of the file with some text\n", 20000);
		const programAnswer answer = runReplace(test, lines + "the end\n",
			{"rereplace", "--window", "20001", "[a-z]+\\nthe end", "END"});
		holds(test, "a window of the whole file finds the match in its last lines", "replaced.txt",
			lines.substr(0, lines.size() - 5) + "END\n");
		test.inTime("without a search of the file for each line", answer, 2);
	}

	const testGroup GROUP("edit", {{"a large edit that is ended", ended}, {"accents in 80,000 lines", accents},
		{"1,500 files moved", movedFiles}, {"3,000 edits in a batch", manyEdits}, {"a file of one long line", oneLongLine},
		{"40,000 matches of one command", manyMatches}, {"one edit among 40,000 functions", oneOfMany},
		{"a long anchor that is not there", longAnchor}, {"400 functions renamed", renamedFunctions},
		{"30,000 functions added", addedFunctions}, {"many matches in one line", manyInOneLine},
		{"a hinted anchor for a long line", longLines},
		{"a window of a whole file", windowOfWholeFile}});
}
