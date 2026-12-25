// Exact sizes in find, hash, stat and ls, find's own -size forms, and one file selection for find, hash and du.
#include "files.h"
#include "folderCalls.h"
#include "regex.h"
#include "testCase.h"

namespace {
	void writeFilled(testCase& test, const std::string& name, char with, std::size_t bytes) {
		test.write(name, std::string(bytes, with));
	}

	// 135000 bytes and 131000 bytes would round to 132KB and 128KB, so only the exact bytes say which side of +128k
	// (131072 bytes) each is on: every row shows them, filtered or not.
	void nearThreshold(testCase& test) {
		writeFilled(test, "sizes/over.raw", 'x', 135000);
		writeFilled(test, "sizes/under.raw", 'x', 131000);
		const programAnswer over = test.ft({"find", "--size", "+128k", "sizes"});
		test.check("find under a size filter lists the exact bytes of each file", over.exit == 0
			&& regex::matches(R"(~^  135000  \S+ \S+  \S+/over\.raw$~m)", over.output) && !over.says("under.raw"), over.all());
		const programAnswer none = test.ft({"find", "--size", "+1000k", "sizes"});
		test.check("find names the threshold a size filter compared, in bytes",
			none.exit == 2 && none.says("size +1000k (over 1024000 bytes)"), none.all());
		const programAnswer named = test.ft({"find", "--name", "*.raw", "sizes"});
		test.check("find without a size filter lists the exact bytes too, never a rounded size alone", named.exit == 0
			&& regex::matches(R"(~^  131000  \S+ \S+  \S+/under\.raw$~m)", named.output) && !named.says("KB"), named.all());
	}

	void letterCase(testCase& test) {
		for(const std::string name : {"IMG_1.CR2", "img_2.cr2", "Img_3.Cr2", "notes.txt"}) test.write("raw/" + name, "raw");
		const programAnswer any = test.ft({"find", "--iname", "*.cr2", "raw"});
		test.check("find iname matches a glob in any case", any.exit == 0 && any.says("3 files") && any.says("IMG_1.CR2")
			&& any.says("Img_3.Cr2") && !any.says("notes.txt"), any.all());
		const programAnswer exact = test.ft({"find", "--name", "*.cr2", "raw"});
		test.check("find name stays case-sensitive", exact.exit == 0 && exact.says("1 file"), exact.all());
	}

	void writeForms(testCase& test) {
		writeFilled(test, "forms/page.bin", 'x', 4096);
		writeFilled(test, "forms/short.bin", 'x', 4095);
		writeFilled(test, "forms/tiny.bin", 'x', 10);
		writeFilled(test, "forms/ten.bin", 'x', 10240);
	}

	// c for bytes, k, M and G, and a bare size for exactly that size.
	void sizeForms(testCase& test) {
		writeForms(test);
		const programAnswer over = test.ft({"find", "--size", "+4095c", "forms"});
		test.check("find --size +4095c keeps a 4096-byte file and drops a 4095-byte one",
			over.exit == 0 && over.says("/page.bin") && !over.says("short.bin") && !over.says("tiny.bin"), over.all());
		const programAnswer exact = test.ft({"find", "--size", "4096c", "forms"});
		test.check("find --size 4096c finds exactly 4096 bytes", exact.exit == 0
			&& regex::matches(R"(~^    4096  \S+ \S+  \S+/page\.bin$~m)", exact.output) && !exact.says("short.bin")
			&& !exact.says("ten.bin"), exact.all());
		const programAnswer under = test.ft({"find", "--size", "-1k", "forms"});
		test.check("find --size -1k keeps only what is under 1024 bytes",
			under.exit == 0 && under.says("/tiny.bin") && !under.says("page.bin"), under.all());
		const programAnswer kilobytes = test.ft({"find", "--size", "10k", "forms"});
		test.check("find --size 10k finds exactly 10240 bytes", kilobytes.exit == 0 && kilobytes.says("/ten.bin")
			&& !kilobytes.says("page.bin") && text::startsWith(kilobytes.output, "1 file, 10240 bytes;"), kilobytes.all());
		const programAnswer megabyte = test.ft({"find", "--size", "-1M", "forms"});
		test.check("find --size -1M still works",
			megabyte.exit == 0 && text::startsWith(megabyte.output, "4 files, 18441 bytes;"), megabyte.all());
	}

	void exactElsewhere(testCase& test) {
		writeForms(test);
		files::copy("forms/page.bin", "forms/again.bin");
		const programAnswer hashed = test.ft({"hash", "--compare", "forms/page.bin", "forms/again.bin", "forms/tiny.bin"});
		test.check("hash gives the exact bytes of a group of identical files", hashed.exit == 0
			&& regex::matches(R"(~these 2 are identical \(\S+ \S+, 4096 bytes\)~)", hashed.output), hashed.all());
		const programAnswer stat = test.ft({"stat", "forms/ten.bin"});
		test.check("stat gives the exact bytes in its one line", stat.exit == 0 && stat.says("a file of 10240 bytes, "),
			stat.all());
		const programAnswer listed = test.ft({"ls", "forms"});
		test.check("ls rows give exact bytes", listed.exit == 0
			&& regex::matches(R"(~^   10240  \S+ \S+  \S+/ten\.bin$~m)", listed.output)
			&& text::startsWith(listed.output, "5 files, 22537 bytes;"), listed.all());
	}

	void writeDuplicates(testCase& test) {
		for(const std::string name : {"a1", "a2", "a3", ".hidden/a4"}) writeFilled(test, name + ".dat", 'a', 100);
		for(const std::string name : {"b1", "b2"}) writeFilled(test, name + ".dat", 'b', 50);
		writeFilled(test, "c.dat", 'c', 10);
		writeFilled(test, "d.log", 'd', 11);
	}

	void hashSelection(testCase& test) {
		writeDuplicates(test);
		const programAnswer visible = folderCalls::ft(test, {"hash", "--compare", "--exclude", ".*", test.folder()});
		test.check("hash compare ends its verdict with the duplicate groups and the bytes keeping one of each frees",
			visible.exit == 0 && text::startsWith(visible.output, "7 files: 5 identical, 2 differ; 2 duplicate groups,"
				" 250 bytes reclaimable by keeping one of each\n"), visible.all());
		test.check("hash compare lists the group that frees most first, with its exact size, and the unique files on one"
			" line",
			regex::matches(R"(~^these 3 are identical, one and 2 copies \(sha256 \S+, 100 bytes\): a1\.dat, a2\.dat, a3\.dat\n)"
				R"(these 2 are identical \(sha256 \S+, 50 bytes\): b1\.dat, b2\.dat\nthese 2 are unique: c\.dat, d\.log$~m)",
				visible.output) && !visible.says("a4"), visible.output);
		const programAnswer all = folderCalls::ft(test, {"hash", "--compare", test.folder()});
		test.check("hash walks a hidden folder unless exclude names it", all.says(".hidden/a4.dat")
			&& all.says("2 duplicate groups, 350 bytes reclaimable"), all.output);
		const programAnswer picked = folderCalls::ft(test, {"hash", "--compare", "--name", "b*", "--size", "+49c",
			test.folder()});
		test.check("hash picks files by name and size as find does", picked.exit == 0
			&& text::startsWith(picked.output, "all 2 files are identical")
			&& picked.says("1 duplicate group, 50 bytes reclaimable"), picked.output);
		const programAnswer none = test.ft({"hash", "--compare", "--name", "*.none", test.folder()});
		test.check("hash says the selection matched nothing",
			none.exit == 2 && text::startsWith(none.output, "no file matching name *.none to hash"), none.output);
		const programAnswer apart = test.ft({"hash", "--compare", "c.dat", "d.log"});
		test.check("hash compare with no copies says there are none",
			text::startsWith(apart.output, "all 2 files differ; no duplicates"), apart.output);
	}

	void findAndDuSelection(testCase& test) {
		writeDuplicates(test);
		const programAnswer found = folderCalls::ft(test, {"find", "--exclude", ".*", "--name", "a*", test.folder()});
		test.check("find exclude passes over a hidden folder",
			found.exit == 0 && text::startsWith(found.output, "3 files, 300 bytes;") && !found.says("a4"), found.output);
		const programAnswer logs = folderCalls::ft(test, {"du", "--name", "*.log", test.folder()});
		test.check("du counts only the files its selection picks, and says so", logs.exit == 0
			&& text::startsWith(logs.output, "11 bytes in 1 file under ")
			&& logs.says("note: counted only files matching name *.log"), logs.all());
		const programAnswer small = folderCalls::ft(test,
			{"du", "--type", "f", "--size", "-60c", "--exclude", ".hidden", test.folder()});
		test.check("du takes size, type and exclude as find does", text::startsWith(small.output, "121 bytes in 4 files"),
			small.all());
	}

	const testGroup GROUP("unit", {{"find near a size threshold", nearThreshold}, {"find in any letter case", letterCase},
		{"find --size forms", sizeForms}, {"exact sizes in hash, stat and ls", exactElsewhere},
		{"hash with find's selection", hashSelection}, {"find and du with one selection", findAndDuSelection}});
}
