// ft on large files, many edits and many files, with a cap on its memory where it is to stream.
#include "files.h"
#include "testCase.h"

namespace {
	const std::string B = "@@ft-stress-5f4e3d2c@@";

	// So many megabytes for the work, over the room the program's code and libraries take.
	constexpr long long megabytes(long long count) {
		return count * 1024 + 65536;
	}

	std::string replacing(const std::string& anchor, const std::string& with) {
		return B + " replace\n" + anchor + "\n" + B + " with\n" + with + "\n";
	}

	void aLargeLog(testCase& test) {
		std::string lines;
		for(int number = 1; number <= 400000; number++) {
			lines += "line " + std::to_string(number) + " status=old padding padding\n";
		}
		test.write("big.log", lines);
		const std::string size = text::format("%.1f", static_cast<double>(lines.size()) / 1048576);
		const programAnswer replaced = test.ft({"replace", "status=old", "status=new", "big.log"},
			{.addressSpaceKilobytes = megabytes(32)});
		test.check("streaming replace, " + size + "MB @32M limit", replaced.exit == 0, replaced.errors);
		const programAnswer counted = test.ft({"grep", "-c", "status=new", "big.log"},
			{.addressSpaceKilobytes = megabytes(32)});
		test.check("grep -c over the same file", counted.exit == 0 && counted.says(": 400000 matching lines"), counted.all());
		const programAnswer edited = test.ft({"batch", "big.log"},
			{.input = replacing("line 200000 status=new padding padding", "MIDDLE")});
		test.check("batch one edit in a 20MB file", edited.exit == 0, edited.errors);
	}

	void aThousandEdits(testCase& test) {
		std::string lines;
		std::string payload;
		for(int number = 1; number <= 2000; number++) lines += text::format("key%04d = 0\n", number);
		for(int number = 1; number <= 1000; number++) {
			payload += replacing(text::format("key%04d = 0", number), text::format("key%04d = 1", number));
		}
		test.write("many.ini", lines);
		const programAnswer edited = test.ft({"batch", "many.ini"}, {.input = payload});
		test.check("1000 edits in one batch", edited.exit == 0 && text::countOf(test.read("many.ini"), "= 1") == 1000,
			edited.errors);
		const programAnswer shown = test.ft({"show", "many.ini", "1", "5"});
		test.check("show a slice of a 2000-line file", shown.exit == 0, shown.errors);
	}

	void fiftyFiles(testCase& test) {
		Strings batch = {"batch"};
		for(int number = 1; number <= 50; number++) {
			batch.push_back(test.pathOf(text::format("f%02d.txt", number)));
			test.write(batch.back(), "head\nshared block\ntail\n");
		}
		const programAnswer whole = test.ft(batch, {.input = replacing("shared block", "replaced block")});
		int changed = 0;
		for(int number = 1; number <= 50; number++) {
			if(text::contains(test.read(text::format("f%02d.txt", number)), "replaced block")) changed++;
		}
		test.check("50 files in one batch", whole.exit == 0 && changed == 50, whole.errors);
		test.write("f50.txt", "different\n");
		const programAnswer missed = test.ft(batch, {.input = replacing("replaced block", "third block")});
		test.check("50-file miss fails only that file", missed.exit == 2
			&& text::contains(test.read("f01.txt"), "third block")
			&& test.read("f50.txt") == "different\n", missed.errors);
	}

	void largeTexts(testCase& test) {
		test.write("oneline.txt", text::repeat("a", 4000000) + "NEEDLE" + text::repeat("b", 4000000) + "\n");
		const programAnswer replaced = test.ft({"replace", "NEEDLE", "FOUND", "oneline.txt"},
			{.addressSpaceKilobytes = megabytes(256)});
		test.check("8MB single line replace", replaced.exit == 0, replaced.errors);
		const programAnswer written = test.ft({"write", "written.txt"}, {.input = text::repeat("payload line\n", 400000)});
		test.check("write a 5MB file",
			written.exit == 0 && files::size(test.pathOf("written.txt")) > 4000000, written.errors);
	}

	const testGroup GROUP("stress", {{"a large log", aLargeLog, company::none},
		{"a thousand edits", aThousandEdits, company::none},
		{"fifty files", fiftyFiles, company::none}, {"large texts", largeTexts, company::none}});
}
