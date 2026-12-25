// Data that ft diff once compared in too much memory or time, or not at all.
#include "smallStack.h"
#include "testCase.h"

namespace {
	constexpr long long SECONDS = 10;
	constexpr long long MEGABYTE = 1 << 20;

	programAnswer compared(const std::string& left, const std::string& right) {
		return smallStack::ft({"diff", left, right}, {.addressSpaceKilobytes = 1400000, .processorLimit = SECONDS});
	}

	// Its paths take a megabyte for each item.
	std::string longPaths(long long items, const std::string& item) {
		return "{\"" + text::repeat("k", MEGABYTE) + "\":[" + text::repeat(item + ",", items - 1) + item + "]}\n";
	}

	void pathsOfBothFiles(testCase& test) {
		test.write("one.json", longPaths(300, "1"));
		test.write("two.json", longPaths(300, "2"));
		test.write("few.json", "{\"a\":1}\n");
		test.answers("one file with paths of 300 MB is compared by key", compared("one.json", "few.json"), 0,
			"differ as JSON data in 301 leaves");
		test.answers("two of them are over the limit together, and compared as text",
			compared("one.json", "two.json"), 0, "differ in 1 place");
	}

	void manyColons(testCase& test) {
		const std::string start = "a: [abc, x" + text::repeat(":a", 1000000) + "]\nb: ";
		test.write("one.yaml", start + "1\n");
		test.write("two.yaml", start + "2\n");
		test.answers("a flow scalar with a million colons is read", compared("one.yaml", "two.yaml"), 0,
			"differ as YAML data in 1 leaf");
	}

	void blanksInKey(testCase& test) {
		const std::string start = "k" + text::repeat(" ", 400000) + "x : 1\nb: ";
		test.write("one.yaml", start + "1\n");
		test.write("two.yaml", start + "2\n");
		test.answers("a key with 400,000 blanks takes little time", compared("one.yaml", "two.yaml"), 0,
			"differ as YAML data in 1 leaf");
	}

	const testGroup GROUP("deepInput", {{"paths of both files compared", pathsOfBothFiles},
		{"a YAML scalar with many colons", manyColons}, {"a YAML key with many blanks", blanksInKey}});
}
