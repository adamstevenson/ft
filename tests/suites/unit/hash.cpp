// ft hash: checksums as sha256sum prints them, and which files are identical.
#include "hash.h"
#include "recordMode.h"
#include "regex.h"
#include "testCase.h"
#include "testEnvironment.h"

namespace {
	void writeFiles(testCase& test) {
		for(const std::string& name : Strings{"a", "b", "c"}) test.write("hash/" + name + ".txt", "same\n");
		test.write("hash/d.txt", "other\n");
	}

	void checksums(testCase& test) {
		writeFiles(test);
		const programAnswer sha = test.ft({"--relative-to", test.folder(), "hash", test.pathOf("hash/a.txt")},
			{.folder = "/"});
		test.check("hash prints a sha256 the way sha256sum does", sha.exit == 0
			&& sha.rows() == hash::ofText("same\n", "sha256") + "  hash/a.txt\n", sha.all());
		const programAnswer md5 = test.ft({"hash", "--algorithm", "md5", "hash/d.txt"});
		test.check("hash --algorithm md5", md5.exit == 0
			&& text::startsWith(md5.rows(), hash::ofText("other\n", "md5") + "  hash/d.txt"), md5.all());
		const programAnswer unknown = test.ft({"hash", "--algorithm", "crc", "hash/a.txt"});
		test.check("hash refuses an unknown algorithm", unknown.exit == 1 && unknown.complains("sha256"), unknown.errors);
		const programAnswer missing = test.ft({"hash", "hash/zz.txt"});
		test.check("hash of a missing file is an error", missing.exit == 1 && missing.complains("zz.txt"), missing.errors);
		const std::string same = test.pathOf("hash/a.txt");
		const std::string other = test.pathOf("hash/d.txt");
		const recordedCall record = recordedCall::of(test, {"hash", same, other}, {.folder = "/"});
		test.check("hash --records data is hash TAB path",
			record.data == hash::ofText("same\n", "sha256") + "\t" + same + "\n"
			+ hash::ofText("other\n", "sha256") + "\t" + other + "\n", record.printed);
	}

	void identicalFiles(testCase& test) {
		writeFiles(test);
		const programAnswer listed = test.ft({"hash", "hash/*.txt"});
		test.check("hash notes identical files in a list", listed.exit == 0
			&& listed.says("note: identical: hash/a.txt = hash/b.txt = hash/c.txt"), listed.all());
		const programAnswer compared = test.ft({"hash", "--compare", "hash"});
		test.check("hash --compare groups identical files and names the one that differs", compared.exit == 0
			&& text::startsWith(compared.output, "4 files: 3 identical, 1 differs") && compared.says("these 3 are identical")
			&& regex::matches("~^this one differs.*hash/d\\.txt~m", compared.output), compared.all());
		const programAnswer same = test.ft({"hash", "--compare", "hash/a.txt", "hash/b.txt"});
		test.check("hash --compare says when all are identical", same.exit == 0
			&& text::startsWith(same.output, "all 2 files are identical"), same.all());
	}

	// OpenSSL's settings may name providers without a digest, as those of a machine held to FIPS do.
	void digestTurnedOff(testCase& test) {
		writeFiles(test);
		test.write("openssl.cnf",
			"openssl_conf = start\n[start]\nproviders = named\n[named]\nbase = base\n[base]\nactivate = 1\n");
		const programAnswer refused = test.ft({"hash", "--algorithm", "md5", "hash/a.txt"},
			{.environment = testEnvironment::with({{"OPENSSL_CONF", test.pathOf("openssl.cnf")}})});
		test.answers("hash says that OpenSSL's settings leave a digest out", refused, 1,
			"OpenSSL cannot compute md5 with its settings");
	}

	const testGroup GROUP("unit", {{"hash of files", checksums}, {"hash of identical files", identicalFiles},
		{"hash without its digest", digestTurnedOff}});
}
