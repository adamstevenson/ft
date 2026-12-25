// Documents and folders of many levels, read with a small stack: YAML and folders compared, secrets looked for in
// folders, and the packed formats of decode.
#include "base64.h"
#include "smallStack.h"
#include "testCase.h"

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace {
	constexpr long long MANY_LEVELS = 200000;
	// The system takes no path much deeper than 2,000 folders, and the time to walk one grows with the square of this.
	constexpr int DEEPEST_FOLDER = 1300;

	// Two files that differ in their one value, 0 and 1.
	programAnswer comparison(testCase& test, const std::string& before, const std::string& after) {
		test.write("a.yaml", before + "0" + after + "\n");
		test.write("b.yaml", before + "1" + after + "\n");
		return smallStack::ft({"diff", "a.yaml", "b.yaml"});
	}

	struct shape {
		std::string name;
		std::string open;
		std::string close;
	};

	const std::vector<shape> SHAPES = {{"items on one line", "- ", ""}, {"flow lists", "[", "]"},
		{"flow maps", "{a: ", "}"}};

	std::string start(const shape& nested) {
		if(nested.close.empty()) return "";
		return "a: ";
	}

	void yamlByKey(testCase& test) {
		for(const shape& nested : SHAPES) {
			const programAnswer compared = comparison(test, start(nested) + text::repeat(nested.open, MANY_LEVELS),
				text::repeat(nested.close, MANY_LEVELS));
			test.answers("YAML of 200,000 levels is compared by key: " + nested.name, compared, 0,
				"differ as YAML data in 1 leaf");
			test.check("and the path of the leaf is shortened: " + nested.name, compared.all().size() < 2000);
		}
	}

	void jsonByKey(testCase& test) {
		test.write("a.json", smallStack::nested("{\"a\":[", "0", "]}", MANY_LEVELS));
		test.write("b.json", smallStack::nested("{\"a\":[", "1", "]}", MANY_LEVELS));
		test.answers("JSON of 400,000 levels is compared by key", smallStack::ft({"diff", "a.json", "b.json"}), 0,
			"differ as JSON data in 1 leaf");
	}

	void yamlComparedAsText(testCase& test) {
		const std::string opening = "a: " + text::repeat("[", MANY_LEVELS);
		test.answers("lists that never close are no YAML", comparison(test, opening, ""), 0, "differ in 1 place");
		test.answers("leaves whose paths would take gigabytes are compared as text",
			comparison(test, opening, text::repeat(", 1]", MANY_LEVELS)), 0, "differ in 1 place");
	}

	void yamlOfManyBlocks(testCase& test) {
		constexpr long long LEVELS = 3000;
		std::string content;
		for(long long level = 0; level < LEVELS; level++) content += text::repeat(" ", level) + "a:\n";
		content += text::repeat(" ", LEVELS) + "a: ";
		test.answers("so are mappings below one another by key", comparison(test, content, ""), 0,
			"differ as YAML data in 1 leaf");
	}

	void longScalar(testCase& test) {
		test.answers("a scalar of 4 MB in a flow list is read", comparison(test, "a: [" + text::repeat("x", 4000000), "]"), 0,
			"differ as YAML data in 1 leaf");
	}

	struct packedShape {
		std::string format;
		std::string open;
		std::string value;
		std::string close;
	};

	programAnswer decoded(testCase& test, const packedShape& nested, long long levels) {
		test.write("packed", smallStack::nested(nested.open, nested.value, nested.close, levels));
		return smallStack::ft({"decode", "--as", nested.format, "--file", "packed"});
	}

	void packedDocuments(testCase& test) {
		const std::vector<packedShape> shapes = {{"msgpack", "\x91", "\x01", ""}, {"msgpack", "\x81\xa1" "a", "\x01", ""},
			{"cbor", "\x81", "\x01", ""}, {"cbor", "\x9f", "\x01", "\xff"}, {"cbor", "\xa1" "aa", "\x01", ""},
			{"cbor", "\xc1", "\x01", ""}, {"php", "a:1:{i:0;", "i:1;", "}"}, {"php", "O:1:\"A\":1:{s:1:\"a\";", "i:1;", "}"}};
		for(const packedShape& nested : shapes) {
			test.answers(nested.format + " of 200,000 levels is decoded", decoded(test, nested, MANY_LEVELS), 0,
				"UTF-8 text");
		}
	}

	// Each key within a key once took twice the memory of the one around it.
	void keysWithinKeys(testCase& test) {
		const std::vector<packedShape> shapes = {{"msgpack", "\x81", "\x01", "\x01"}, {"cbor", "\xa1", "\x01", "\x01"},
			{"php", "a:1:{", "i:1;", "i:1;}"}};
		for(const packedShape& nested : shapes) {
			test.answers(nested.format + " with maps for keys is decoded", decoded(test, nested, 5), 0, "UTF-8 text");
			for(const long long levels : {6LL, 100LL, MANY_LEVELS}) {
				test.answers("with " + std::to_string(levels) + " within one another it is refused",
					decoded(test, nested, levels), 1, "its keys hold maps");
			}
		}
	}

	void deepClaims(testCase& test) {
		const std::string claims = smallStack::nested("[", "", "]", MANY_LEVELS);
		test.write("token", base64::encoded(R"({"alg":"none"})") + "." + base64::encoded(claims) + ".");
		test.answers("claims too deep to be laid out are shown as they are",
			smallStack::ft({"decode", "--as", "jwt", "--file", "token"}), 0, "claims: [[[[[");
	}

	// Below the folder of that name, made one within the other as no path to the last would be short enough.
	void makeDeepFolder(testCase& test, const std::string& name, const std::string& content) {
		test.makeFolder(name);
		int folder = open(test.pathOf(name).c_str(), O_DIRECTORY);
		for(int level = 0; level < DEEPEST_FOLDER; level++) {
			mkdirat(folder, "d", 0755);
			const int below = openat(folder, "d", O_DIRECTORY);
			close(folder);
			folder = below;
		}
		const int file = openat(folder, "f", O_CREAT | O_WRONLY, 0644);
		test.check("the deepest file of " + name + " is written",
			write(file, content.data(), content.size()) == static_cast<ssize_t>(content.size()));
		close(file);
		close(folder);
	}

	void deepFolders(testCase& test) {
		makeDeepFolder(test, "one", "password=\"hunter2hunter2X9\"\n");
		makeDeepFolder(test, "two", "nothing\n");
		test.answers("folders within one another are compared", smallStack::ft({"diff", "one", "two"}), 0,
			"one/ and two/: 1 differs, 0 identical");
		test.answers("and searched for secrets", smallStack::ft({"secrets", "one"}), 0, "secret in 1 file");
	}

	const testGroup GROUP("deepInput", {{"YAML by key", yamlByKey}, {"JSON by key", jsonByKey},
		{"YAML as text", yamlComparedAsText},
		{"YAML of many blocks", yamlOfManyBlocks}, {"a long YAML scalar", longScalar}, {"packed documents", packedDocuments},
		{"keys within keys", keysWithinKeys}, {"deep claims", deepClaims}, {"deep folders", deepFolders}});
}
