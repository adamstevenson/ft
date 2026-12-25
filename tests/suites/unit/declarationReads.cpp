// How ft outline, def and index read what is no plain UTF-8 file, and what they say of what they cannot read.
#include "testArchives.h"
#include "testCase.h"

#include <unistd.h>

namespace {
	const std::string SOURCE = "function big() {\n\treturn 1;\n}\n";

	std::string inUtf16(const std::string& text) {
		std::string encoded = "\xFF\xFE";
		for(const char letter : text) encoded += std::string{letter, '\0'};
		return encoded;
	}

	void decodedFiles(testCase& test) {
		test.write("wide.js", inUtf16(SOURCE));
		test.same("outline decodes a UTF-16 file", test.ft({"outline", "wide.js"}).output,
			"wide.js: 1 declaration in 3 lines, UTF-16LE decoded to UTF-8\n    1: function big() {  (lines 1-3)\n");
		test.answers("def does", test.ft({"def", "big", "wide.js"}), 0,
			"wide.js: big, 3 line(s), L1-3, UTF-16LE decoded to UTF-8\n\n1:function big() {\n");
		test.write("packed.js", testArchives::gzip(SOURCE));
		test.answers("outline decompresses a file", test.ft({"outline", "packed.js"}), 0,
			"1: function big() {  (lines 1-3)");
	}

	void refusedFiles(testCase& test) {
		test.makeFolder("folder");
		test.write("binary.js", std::string("\0\1\0\2abc", 7));
		test.answers("outline refuses a binary file", test.ft({"outline", "binary.js"}), 1,
			"refusing binary file: binary.js");
		test.answers("and a folder", test.ft({"outline", "folder"}), 1, "this is a folder, and a file is needed: folder");
		test.answers("and a file that is not there", test.ft({"outline", "none.js"}), 1, "no such file: none.js");
	}

	void indexOfDecodedFiles(testCase& test) {
		test.write("tree/wide.js", inUtf16(SOURCE));
		test.answers("index decodes a UTF-16 file", test.ft({"index", "tree"}), 0, "wide.js:1: function big() {");
	}

	void indexOfClosedPaths(testCase& test) {
		if(::geteuid() == 0) return;
		test.write("tree/a.js", SOURCE);
		test.write("tree/shut.js", SOURCE, 0200);
		test.makeFolder("tree/closed", 0);
		test.same("index names what it could not read, and does not count it", test.ft({"index", "tree"}).lines(),
			Strings{"1 declaration in 1 code file under tree", "a.js:1: function big() {",
				"note: could not read tree/shut.js, tree/closed/ (mode 0000: not entered, not listed)"});
		test.write("tree/a.js", "\n");
		test.answers("also when it found nothing", test.ft({"index", "tree"}), 2,
			"no declarations in 1 code file under tree; could not read tree/shut.js, tree/closed/");
	}

	const testGroup GROUP("unit", {{"declarations of decoded files", decodedFiles},
		{"declarations of what is no text", refusedFiles}, {"an index of decoded files", indexOfDecodedFiles},
		{"an index of a tree with closed paths", indexOfClosedPaths}});
}
