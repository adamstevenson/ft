// ft show of UTF-16 and UTF-32 text, of a file without a final newline, and of a data file too big to print whole.
#include "encoding.h"
#include "regex.h"
#include "testCase.h"

namespace {
	std::string inCharset(const std::string& text, const std::string& charset) {
		return encoding::converted(text, charset, "UTF-8").value_or("");
	}

	// Wide text is full of NUL bytes; its byte order mark tells it from binary, which is still refused.
	void wideText(testCase& test) {
		const std::string text = "first line\r\nzero\u200Bwidth\r\nthird\r\n";
		test.write("le.txt", "\xFF\xFE" + inCharset(text, "UTF-16LE"));
		test.write("be32.txt", std::string("\0\0\xFE\xFF", 4) + inCharset(text, "UTF-32BE"));
		const programAnswer whole = test.ft({"show", "le.txt"});
		test.check("show reads a UTF-16LE file decoded, with line numbers and its encoding named", whole.exit == 0
			&& whole.says("le.txt: lines 1-3 of 3 (end of file), UTF-16LE decoded to UTF-8, CRLF line endings")
			&& whole.says("2:zero\u200Bwidth\n")
			&& whole.says("note: hidden characters: U+200B ZERO WIDTH SPACE at 2:5"), whole.all());
		const programAnswer range = test.ft({"show", "be32.txt", "3"});
		test.check("show reads a range of a UTF-32BE file",
			range.exit == 0 && range.says("3:third\n") && range.says("UTF-32BE decoded"), range.all());
		test.write("blob.bin", std::string("a\0b", 3));
		const programAnswer binary = test.ft({"show", "blob.bin"});
		test.check("show still refuses a binary file with no byte order mark",
			binary.exit == 1 && binary.complains("refusing binary file"), binary.all());
	}

	void finalNewline(testCase& test) {
		test.write("open.txt", "one\ntwo");
		test.write("closed.txt", "one\ntwo\n");
		const programAnswer open = test.ft({"show", "open.txt"});
		test.check("show says when a file has no final newline", open.says("no final newline"), open.output);
		const programAnswer closed = test.ft({"show", "closed.txt"});
		test.check("show says nothing of the final newline when there is one", closed.exit == 0
			&& !closed.says("final newline"), closed.output);
	}

	void bigCsv(testCase& test) {
		std::string rows = "id,region,amount\n";
		for(int row = 0; row < 30000; row++) rows += std::to_string(row) + ",EU," + std::to_string(row % 97) + "\n";
		test.write("big.csv", rows);
		const programAnswer head = test.ft({"show", "big.csv"});
		test.check("show of a big CSV prints the head and points at ft_table, naming the threshold", head.exit == 0
			&& regex::matches("~^20:18,EU,18$~m", head.output) && !regex::matches("~^21:~m", head.output)
			&& head.says("over the 256KB a read with no range prints whole") && head.says("ft_table"), head.output);
		const programAnswer range = test.ft({"show", "big.csv", "29999", "30001"});
		test.check("show of a big CSV with a range reads that range",
			regex::matches("~^30001:29999,EU,~m", range.output) && !range.says("note:"), range.output);
		test.write("small.csv", "id,region\n1,EU\n");
		const programAnswer small = test.ft({"show", "small.csv"});
		test.check("show of a small CSV reads it whole with no note", !small.says("note:") && small.says("1,EU"),
			small.output);
	}

	const testGroup GROUP("unit", {{"show of wide text", wideText}, {"show and the final newline", finalNewline},
		{"show of a big CSV", bigCsv}});
}
