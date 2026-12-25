// ft json: elements by a path with wildcards and descent, and those of them a condition keeps.
#include "testCase.h"

namespace {
	// Album a holds a sub-album with photos of its own, which albums[*].photos[*] does not reach and ..photos[*] does. A
	// photo with no hidden key is not hidden; one with no rating is not rated >= 4.
	const std::string ALBUMS = R"({"albums":[{"name":"a","photos":[{"id":1,"rating":5},{"id":2,"rating":3},)"
		R"({"id":3,"rating":4,"hidden":true}],"albums":[{"name":"a1","photos":[{"id":4,"rating":4},{"id":5,"rating":2}]}]},)"
		R"({"name":"b","photos":[{"id":6,"rating":4.5,"hidden":false},{"id":7}]}]})";

	void wildcards(testCase& test) {
		test.write("albums.json", ALBUMS);
		const programAnswer both = test.ft({"json", "--path", "albums[*].photos[*]", "--where", "rating>=4,hidden!=true",
			"albums.json"});
		test.check("json where counts the elements a wildcard path selects that pass every condition", both.exit == 0
			&& text::startsWith(both.output, "albums[*].photos[*]: 2 of 5 values have rating>=4 and hidden!=true")
			&& both.says("\"id\":6") && !both.says("\"id\":3"), both.all());
		const programAnswer joined = test.ft({"json", "--path", "albums[*].photos[*]", "--where", "rating>=4 && hidden==true",
			"albums.json"});
		test.check("json where reads && and == as table where does; the bound was read as \"4 && hidden==true\" before",
			joined.exit == 0 && joined.says("\"id\":3")
			&& text::startsWith(joined.output, "albums[*].photos[*]: 1 of 5 values has rating>=4 and hidden==true"),
			joined.all());
		const programAnswer none = test.ft({"json", "--path", "albums[*].photos[*]", "--where", "rating>9", "albums.json"});
		test.check("json where that keeps nothing exits 2 saying so", none.exit == 2
			&& none.says("none of 5 values has rating>9"), none.all());
		const programAnswer pathless = test.ft({"json", "--where", "rating>=4", "albums.json"});
		test.check("json where without a path says to give one", pathless.exit == 1 && pathless.complains("give path too"),
			pathless.errors);
	}

	void descent(testCase& test) {
		test.write("albums.json", ALBUMS);
		const programAnswer rated = test.ft({"json", "--path", "..photos[*]", "--where",
			"rating>=4,hidden!=true", "albums.json"});
		test.check("json ..key reaches every level, sub-albums included", rated.exit == 0
			&& text::startsWith(rated.output, "..photos[*]: 3 of 7 values have rating>=4 and hidden!=true")
			&& rated.says(R"(albums[0].albums[0].photos[0] = {"id":4,"rating":4})"), rated.all());
		const programAnswer all = test.ft({"json", "--path", "..photos[*]", "albums.json"});
		test.check("json ..key without where counts every element",
			all.exit == 0 && text::startsWith(all.output, "..photos[*]: 7 values"), all.all());
		test.write("stock.json", R"({"items":[{"qty":0},{"qty":null},{"name":"a"},{"qty":null},{"qty":4}]})");
		const programAnswer mixed = test.ft({"json", "--path", "..qty", "stock.json"});
		test.check("json counts mixed values by type, so nulls are not counted by eye",
			mixed.exit == 0 && text::startsWith(mixed.output, "..qty: 4 values (2 number, 2 null)\n"), mixed.all());
	}

	const testGroup GROUP("unit", {{"json path with wildcards", wildcards}, {"json path at any depth", descent}});
}
