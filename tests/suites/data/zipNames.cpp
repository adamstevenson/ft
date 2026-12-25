// Names in a zip that are not UTF-8: none is packed, and one another program packed on unix comes back byte for byte.
#include "files.h"
#include "testCase.h"

#include <zip.h>

namespace {
	const std::string LATIN = "caf\xE9.txt";
	// What code page 437 makes of it.
	const std::string GUESSED = "caf\u0398.txt";

	void packing(testCase& test) {
		test.write("names/" + LATIN, "latin\n");
		test.write("names/" + GUESSED, "greek\n");
		const programAnswer refused = test.ft({"archive", "create", "a.zip", "names"});
		test.check("a name that is not UTF-8 is not packed into a zip", refused.exit == 1
			&& refused.complains("is not UTF-8") && refused.complains(".tar.gz") && !files::exists("a.zip"),
			refused.all());
		test.answers("a tar takes it", test.ft({"archive", "create", "a.tar.gz", "names"}), 0, "2 files");

		test.write("words/" + GUESSED, "greek\n");
		test.write("words/a\x01.txt", "control\n");
		test.answers("a zip takes any name in UTF-8", test.ft({"archive", "create", "b.zip", "words"}), 0, "2 files");
		test.answers("which are extracted", test.ft({"archive", "--to", "out", "extract", "b.zip"}), 0, "2 files");
		test.check("under the same names", test.read("out/words/" + GUESSED) == "greek\n"
			&& test.read("out/words/a\x01.txt") == "control\n", text::join("\n", files::matching("out/words/*")));
	}

	// The name goes in as it is, without the flag that says UTF-8.
	bool writeLatinZip(const std::string& path, zip_uint8_t system) {
		zip_t* archive = zip_open(path.c_str(), ZIP_CREATE, nullptr);
		if(archive == nullptr) return false;
		const std::string content = "latin\n";
		zip_source_t* source = zip_source_buffer(archive, content.data(), content.size(), 0);
		const zip_int64_t place = zip_file_add(archive, LATIN.c_str(), source, 0);
		const bool isAdded = place == 0 && zip_file_set_external_attributes(archive, 0, 0, system, 0) == 0;
		if(isAdded && zip_close(archive) == 0) return true;
		zip_discard(archive);
		return false;
	}

	void extracting(testCase& test) {
		if(!writeLatinZip("unix.zip", ZIP_OPSYS_UNIX) || !writeLatinZip("dos.zip", ZIP_OPSYS_DOS)) {
			test.stop("cannot write the zips");
		}
		test.answers("a zip made on unix is extracted", test.ft({"archive", "--to", "unix", "extract", "unix.zip"}), 0,
			"1 file");
		test.same("its name has the bytes it was packed with", test.read("unix/" + LATIN), "latin\n");
		test.answers("a zip made on DOS is extracted", test.ft({"archive", "--to", "dos", "extract", "dos.zip"}), 0,
			"1 file");
		test.same("its name is read from code page 437", test.read("dos/" + GUESSED), "latin\n");
	}

	const testGroup GROUP("data", {{"names packed into a zip", packing}, {"names extracted from a zip", extracting}});
}
