// The values of a jsonDocument, which are looked at in place.
#include "jsonDocument.h"
#include "testCase.h"

namespace {
	void textsOfValues(testCase& test) {
		const jsonDocument document = jsonDocument::parse(
			R"(["a text", 12345678901234567890123, [1, 2], {"a": 1}, true])");
		const std::vector<jsonValue> items = document.root().items();
		if(items.size() != 5) test.stop("not five values: " + document.problem());
		test.same("a text is itself", std::string(items[0].text()), "a text");
		for(std::size_t index = 1; index < items.size(); index++) {
			test.same("value " + std::to_string(index) + " is no text and has none", items[index].text().size(), 0);
		}
		test.same("nor has one that is not there", jsonValue().text().size(), 0);
	}

	const testGroup GROUP("support", {{"texts of values", textsOfValues}});
}
