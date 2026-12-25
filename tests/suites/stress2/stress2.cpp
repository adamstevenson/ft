// The second round under load: more files and edits, odd shapes, and less memory.
#include "files.h"
#include "testCase.h"

namespace {
	const std::string B = "@@ft-stress2-77ab99cc@@";

	// So many megabytes for the work, over the room the program's code and libraries take.
	constexpr long long megabytes(long long count) {
		return count * 1024 + 65536;
	}

	std::string replacing(const std::string& anchor, const std::string& with) {
		return B + " replace\n" + anchor + "\n" + B + " with\n" + with + "\n";
	}

	void manyFiles(testCase& test) {
		Strings batch = {"batch"};
		for(int number = 1; number <= 200; number++) {
			batch.push_back(test.pathOf(text::format("n%03d.txt", number)));
			test.write(batch.back(), "a\nmarker\nb\n");
		}
		const programAnswer answer = test.ft(batch, {.input = replacing("marker", "MARKED")});
		int changed = 0;
		for(int number = 1; number <= 200; number++) {
			if(text::contains(test.read(text::format("n%03d.txt", number)), "MARKED")) changed++;
		}
		test.check("200 files in one batch", answer.exit == 0 && changed == 200, "changed " + std::to_string(changed));

		const std::string deep = text::repeat("lvl/", 20) + "leaf.txt";
		const programAnswer written = test.ft({"write", "--parents", deep}, {.input = "deep\n"});
		test.check("write 20 levels deep with --parents",
			written.exit == 0 && files::isFile(test.pathOf(deep)), written.errors);
	}

	void manyEdits(testCase& test) {
		std::string lines;
		std::string payload;
		for(int number = 1; number <= 6000; number++) lines += text::format("k%05d=0\n", number);
		for(int number = 1; number <= 5000; number++) {
			payload += replacing(text::format("k%05d=0", number), text::format("k%05d=1", number));
		}
		test.write("huge.ini", lines);
		const programAnswer answer = test.ft({"batch", "huge.ini"}, {.input = payload});
		test.check("5000 edits in one batch",
			answer.exit == 0 && text::countOf(test.read("huge.ini"), "=1") == 5000, answer.errors);
	}

	void replacingInLongFiles(testCase& test) {
		std::string rows;
		for(int number = 1; number <= 100000; number++) {
			std::string word = "keep";
			if(number % 10 == 0) word = "DROPME";
			rows += "row " + std::to_string(number) + " " + word + "\n";
		}
		test.write("del.log", rows);
		const programAnswer rewritten = test.ft({"rereplace", R"(row (\d+) keep)", "ROW $1 kept", "del.log"},
			{.addressSpaceKilobytes = megabytes(48)});
		test.check("rereplace with backrefs over 90k lines",
			rewritten.exit == 0 && text::startsWith(test.read("del.log"), "ROW 1 kept"), rewritten.errors);

		std::string ended;
		for(int number = 1; number <= 50000; number++) ended += "line " + std::to_string(number) + " old\r\n";
		test.write("crlf.log", ended);
		const programAnswer replaced = test.ft({"replace", "old", "new", "crlf.log"},
			{.addressSpaceKilobytes = megabytes(48)});
		const std::string left = test.read("crlf.log");
		test.check("50k-line CRLF replace keeps CRLF",
			replaced.exit == 0 && text::countOf(left, "\r\n") == 50000 && text::contains(left, "new"), replaced.errors);
		test.write("bin.dat", text::repeat(std::string("text\0binary\n", 12), 100000));
		const programAnswer binary = test.ft({"replace", "text", "x", "bin.dat"}, {.addressSpaceKilobytes = megabytes(48)});
		test.check("large binary file is refused fast",
			binary.exit == 1 && text::contains(text::lower(binary.errors), "binary"), binary.errors);
	}

	void editsInLongFiles(testCase& test) {
		std::string numbers;
		for(int number = 1; number <= 50000; number++) numbers += std::to_string(number) + "\n";
		test.write("short.txt", numbers);
		const programAnswer last = test.ft({"batch", "short.txt"}, {.input = replacing("50000", "TAIL")});
		test.check("replace last of 50k lines",
			last.exit == 0 && text::endsWith(test.read("short.txt"), "TAIL\n"), last.errors);

		std::string block = "block line 1";
		for(int number = 2; number <= 500; number++) block += "\nblock line " + std::to_string(number);
		test.write("bigblock.txt", "head\n" + block + "\ntail\n");
		const programAnswer collapsed = test.ft({"batch", "bigblock.txt"}, {.input = replacing(block, "COLLAPSED")});
		test.check("500-line anchor collapsed to one line",
			collapsed.exit == 0 && test.read("bigblock.txt") == "head\nCOLLAPSED\ntail\n", collapsed.errors);

		std::string generated = "generated 1";
		for(int number = 2; number <= 100000; number++) generated += "\ngenerated " + std::to_string(number);
		test.write("tiny.txt", "seed\n");
		const programAnswer expanded = test.ft({"batch", "tiny.txt"}, {.input = replacing("seed", generated)});
		test.check("one line expanded to 100k lines",
			expanded.exit == 0 && text::countOf(test.read("tiny.txt"), "\n") == 100000, expanded.errors);
	}

	void oneNeedleInALongFile(testCase& test) {
		const programOptions held = {.addressSpaceKilobytes = megabytes(32)};
		std::string lines;
		for(int number = 1; number <= 200000; number++) {
			if(number == 100000) {
				lines += "NEEDLE here\n";
			} else {
				lines += "chaff " + std::to_string(number) + "\n";
			}
		}
		test.write("ctx.log", lines);
		const programAnswer found = test.ft({"grep", "-C", "3", "NEEDLE", "ctx.log"}, held);
		test.check("grep -C 3 over 200k lines @32M", found.exit == 0 && text::countOf(found.output, "\n") == 8, found.all());
		const programAnswer shown = test.ft({"show", "ctx.log", "99999", "100001"}, held);
		test.check("show a slice at line 200k @32M", shown.exit == 0 && shown.says("NEEDLE"), shown.all());
		const Strings replace = {"replace", "NEEDLE", "FOUND", "ctx.log"};
		const programAnswer first = test.ft(replace, held);
		const programAnswer second = test.ft(replace, held);
		test.check("re-running a completed replace exits 2", first.exit == 0 && second.exit == 2,
			first.errors + second.all());
	}

	const testGroup GROUP("stress2", {{"many files", manyFiles, company::none}, {"many edits", manyEdits, company::none},
		{"replacing in long files", replacingInLongFiles, company::none},
		{"edits in long files", editsInLongFiles, company::none},
		{"one needle in a long file", oneNeedleInALongFile, company::none}});
}
