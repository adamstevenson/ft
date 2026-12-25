// How ls counts the lines of large files in any charset, what stat says of one it reads in part, and find lists a file
// dated 1970-01-01.
#include "largeTexts.h"
#include "testCase.h"

namespace {
	using namespace largeTexts;

	std::string manyLines() {
		return text::repeat("line\n", 1700000);
	}

	// Each line is U+0A41, U+0100 and a line break. The first two hold the bytes 0A 00 side by side, which are a line
	// break only where a character starts.
	std::string wideLines() {
		return text::repeat(std::string("\x41\x0A\x00\x01\n\0", 6), 500000);
	}

	void checkCount(testCase& test, const std::string& what, const std::string& content, long long count) {
		test.write("counted.txt", content);
		const std::string total = test.ft({"ls", "--lines", "counted.txt"}).lines()[0];
		test.check("ls counts the lines of " + what,
			regex::matches("~, " + std::to_string(count) + " lines?$~", total), total);
	}

	void severalFiles(testCase& test) {
		test.write("listed/large.txt", manyLines());
		test.write("listed/small.txt", "one\ntwo\n");
		const std::string both = test.ft({"ls", "--lines", "listed"}).lines()[0];
		test.check("ls counts the lines of large and small files", text::contains(both, ", 1700002 lines"), both);
		const std::string large = test.ft({"ls", "--lines", "listed/large.txt"}, {.addressSpaceKilobytes = 40000}).lines()[0];
		test.check("ls counts a large file in little memory", text::endsWith(large, ", 1700000 lines"), large);
	}

	void endingsOfLines(testCase& test) {
		checkCount(test, "no final newline", manyLines() + "end", 1700001);
		checkCount(test, "one line", std::string(9000000, 'x'), 1);
		checkCount(test, "a line break at the end of each stretch",
			text::repeat(std::string(STRETCH_BYTES - 1, 'x') + "\n", 40), 40);
		checkCount(test, "binary", std::string(1, '\0') + manyLines(), 0);
	}

	void wideCharsets(testCase& test) {
		const std::string littleMark = "\xFF\xFE";
		checkCount(test, "UTF-16LE", littleMark + wideLines(), 500000);
		checkCount(test, "UTF-16LE without a final newline", littleMark + wideLines() + std::string("x\0", 2), 500001);
		checkCount(test, "UTF-16BE", "\xFE\xFF" + text::repeat(std::string("\0l\0\n", 4), 1000000), 1000000);
		checkCount(test, "UTF-32LE",
			std::string("\xFF\xFE\0\0", 4) + text::repeat(std::string("l\0\0\0\n\0\0\0", 8), 500000), 500000);
		checkCount(test, "a small UTF-16LE file", littleMark + std::string("a\0\n\0b\0", 6), 2);
		checkCount(test, "a byte order mark alone", littleMark, 0);
	}

	void oldFile(testCase& test) {
		test.write("dated.txt", "old\n");
		test.setTime("dated.txt", 0);
		const programAnswer listed = test.ft({"find", "--name", "dated.txt", "."});
		test.check("find lists a file dated 1970-01-01", text::contains(listed.all(), "dated.txt"), listed.all());
	}

	// stat reads 64 MB, which here end inside a character of two bytes.
	void characterCutByTheLimit(testCase& test) {
		constexpr std::size_t CHARACTERS = 33554432;
		test.write("long.txt", "a" + text::repeat("\u00e9", CHARACTERS));
		const programAnswer run = test.ft({"stat", "long.txt"});
		test.check("stat names the charset of a file it reads in part",
			run.says("; UTF-8, ") && run.says(" in the first 64"), run.all());
	}

	const testGroup GROUP("largeFiles", {{"lines of several files", severalFiles}, {"endings of lines", endingsOfLines},
		{"charsets of wide characters", wideCharsets}, {"a file dated 1970", oldFile},
		{"a character cut by the limit", characterCutByTheLimit}});
}
