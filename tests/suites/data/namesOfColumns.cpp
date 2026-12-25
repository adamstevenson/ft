// How table and json find a column or a key by its name, and what they say of a path that is no file.
#include "testCase.h"

namespace {
	const std::string NAMES = "name,first name,Price,price,qty\nx,Ann,100,1,2\ny,Bob,200,2,3\n";

	void factorsOfProducts(testCase& test) {
		test.write("names.csv", NAMES);
		const std::vector<std::pair<std::string, std::string>> sums = {{"qty*price", "8"}, {"qty*Price", "800"},
			{"QTY*PRICE", "800"}, {"5*4", "8"}};
		for(const auto& [product, sum] : sums) {
			test.answers("the sum of " + product, test.ft({"table", "--sum", product, "names.csv"}), 0,
				"over 2 rows: " + sum + "\n");
		}
		test.answers("a number beside a name is no column", test.ft({"table", "--sum", "price*2", "names.csv"}), 1,
			"no column 'price*2'");
	}

	void conditionsOnNamesWithSpaces(testCase& test) {
		test.write("names.csv", NAMES);
		for(const std::string& condition : Strings{"first name=Ann", "first name = \"Ann\"", "first name~^Ann"}) {
			test.answers("the rows where " + condition,
				test.ft({"table", "--where", "names.csv"}, {.input = condition}), 0, "1 of 2 rows match");
		}
		for(const std::string& condition : Strings{"first name=Ann name=x", "qty=a b name=x", "no such name=x"}) {
			test.answers("a second condition is refused in " + condition,
				test.ft({"table", "--where", "names.csv"}, {.input = condition}), 1, "name in it reads as a second condition");
		}
		test.answers("a key with a space", test.ft({"json", "--stdin", "--where", "Order ID>1"},
			{.input = R"([{"Order ID":5},{"Order ID":1}])"}), 0, "[*]: 1 of 2 values has Order ID>1");
		test.answers("a second condition in json is refused still",
			test.ft({"json", "--stdin", "--where", "Order ID=1 more status=x"}, {.input = R"([{"Order ID":5}])"}), 1,
			"status in it reads as a second condition");
	}

	void namesOfPickedKeys(testCase& test) {
		const std::string document = R"([{"@type":"Person","name":"Ann","first name":"A","x,y":1,"1":2,"a.b":3,"a":{"b":4}}])";
		const std::vector<std::pair<std::string, std::string>> picked = {
			{"@type,name", R"({"@type":"Person","name":"Ann"})"},
			{R"(first name,["x,y"],1)", R"({"first name":"A","x,y":1,"1":2})"},
			{R"(name,["a.b"])", R"({"name":"Ann","a.b":3})"},
			{R"(["a.b"],a.b)", R"({"[\"a.b\"]":3,"a.b":4})"},
			{R"(name,a["b"])", R"({"name":"Ann","a.b":4})"}};
		for(const auto& [keys, object] : picked) {
			test.answers("the keys " + keys, test.ft({"json", "--stdin", "--pick", keys}, {.input = document}), 0,
				"[0] = " + object + "\n");
		}
	}

	void foldersInPlaceOfFiles(testCase& test) {
		test.makeFolder("d");
		for(const std::string& command : Strings{"json", "table"}) {
			test.answers(command + " says that a path is a folder", test.ft({command, "d"}), 1,
				"this is a folder, and a file is needed: d");
			test.answers(command + " says that a path is not there", test.ft({command, "none.txt"}), 1,
				"no such file: none.txt");
		}
	}

	void openFilesWithoutName(testCase& test) {
		test.write("names.csv", NAMES);
		test.write("one.json", "{\"a\":1}");
		const std::string openThenDelete = "exec 9<\"$2\"; rm \"$2\"; exec \"$0\" \"$1\" /dev/fd/9";
		const std::string ft = builtPrograms::path("ft");
		test.answers("table reads a deleted file that is open",
			programAnswer::of({"sh", "-c", openThenDelete, ft, "table", "names.csv"}), 0, "2 rows, 5 columns");
		test.answers("json does as well",
			programAnswer::of({"sh", "-c", openThenDelete, ft, "json", "one.json"}), 0, "object");
	}

	const testGroup GROUP("data", {{"factors of products", factorsOfProducts},
		{"conditions on names with spaces", conditionsOnNamesWithSpaces}, {"names of picked keys", namesOfPickedKeys},
		{"folders in place of files", foldersInPlaceOfFiles}, {"open files without a name", openFilesWithoutName}});
}
