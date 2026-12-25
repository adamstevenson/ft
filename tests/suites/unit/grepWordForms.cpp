// The forms of its word that a line search misses, which ft grep names: a match wrapped over lines, the word under
// another name, and several declarations of it.
#include "answerWords.h"
#include "folderCalls.h"
#include "testCase.h"

namespace {
	void writeClasses(testCase& test) {
		test.write("src/Rates/RateProvider.php", "<?php\nnamespace App\\Rates;\n\ninterface RateProvider {}\n");
		test.write("src/Geo/RateProvider.php", "<?php\nnamespace App\\Geo;\n\ninterface RateProvider {}\n");
		test.write("src/Rates/FixedRates.php", "<?php\nnamespace App\\Rates;\n\n// class OldRates implements RateProvider\n"
			"class FixedRates implements RateProvider, \\JsonSerializable {\n"
			"\tpublic function name() { return RateProvider::class; }\n}\n");
		test.write("src/Rates/EcbRates.php", "<?php\nnamespace App\\Rates;\n\nfinal class EcbRates extends Base implements\n"
			"\t\\Countable,\n\tRateProvider\n{\n}\n");
		test.write("src/Rates/Live/LiveRates.php", "<?php\nnamespace App\\Rates\\Live;\n\nuse App\\Rates\\RateProvider as"
			" Contract;\n\nclass LiveRates implements Contract {\n"
			"\tpublic function make() { return new class implements Contract {}; }\n}\n");
	}

	programAnswer searched(const testCase& test, const std::string& pattern, const std::string& folder) {
		return folderCalls::ft(test, {"grep", "-r", pattern, folder});
	}

	void ofAnInterface(testCase& test) {
		writeClasses(test);
		const std::string zoneRates = "class ZoneRates implements RateProvider {}\n";
		test.write("src/Geo/ZoneRates.php", "<?php\nnamespace App\\Geo;\n\n" + zoneRates);
		const programAnswer run = searched(test, "implements.*RateProvider", "src");
		test.check("grep names a match wrapped over lines, a line that renames the word, and its two declarations",
			run.exit == 0 && answerWords::hasAll(run.output, {
				"note: RateProvider: 1 match runs over several lines, which a line search does not see: src/Rates/EcbRates.php:4-6"
					R"( "final class EcbRates extends Base implements \Countable, RateProvider"; multiline=true matches across lines)",
				"note: 1 line gives RateProvider another name: src/Rates/Live/LiveRates.php:4 \"RateProvider as Contract\", used"
					" there at line 6 \"class LiveRates implements Contract {\"",
				"2 lines declare RateProvider: ", "src/Geo/RateProvider.php:4", "src/Rates/RateProvider.php:4"}), run.all());
		test.write("src/Geo/ZoneRates.php", "<?php\nnamespace App\\Geo;\n" + zoneRates);
		const programAnswer beside = searched(test, "implements.*RateProvider", "src");
		test.check("of two declarations in two folders, each is named with the matches beside it", beside.says("; check which"
			" one each match means (src/Geo/ZoneRates.php beside src/Geo/RateProvider.php"), beside.output);
	}

	void atLineEnds(testCase& test) {
		writeClasses(test);
		const programAnswer ending = searched(test, R"(implements\s+\w+)", "src");
		test.check("grep names a line that ends with the word where the pattern wants more after it", ending.exit == 0
			&& ending.says("note: implements: 1 line ends right after it, so what the pattern wants there is on the next line:"
				R"( src/Rates/EcbRates.php:4 "final class EcbRates extends Base implements"; read on from there)"), ending.all());
		const programAnswer last = searched(test, R"(class \w+ implements)", "src");
		test.check("and none for a pattern that ends with the word", last.exit == 0 && !last.says("right after it"),
			last.all());
		const programAnswer block = folderCalls::ft(test, {"grep", "-r", "--block", "implements RateProvider", "src"});
		test.check("grep --block names the two declarations of its word too",
			block.exit == 0 && block.says("2 lines declare RateProvider: "), block.all());
	}

	void namesGivenToOthers(testCase& test) {
		writeClasses(test);
		test.write("index.ts", "export { RETRY_LIMIT as MAX_RETRIES, TIMEOUT } from './limits';\n");
		test.write("limits.ts",
			"export const MAX_RETRIES = 4;\nexport const RETRY_LIMIT = 6;\nconst cast = given as MAX_RETRIES;\n");
		const std::string givenName = "note: MAX_RETRIES: 1 line gives something else the name MAX_RETRIES: index.ts:1";
		const programAnswer run = searched(test, "MAX_RETRIES", test.folder());
		test.check("grep names a line that gives something else the word for a name, and no cast",
			run.exit == 0 && run.says(givenName + " \"RETRY_LIMIT as MAX_RETRIES\";"), run.all());
		test.check("and shows the line that declares what is meant", run.says("; that is declared at limits.ts:2"
			" \"export const RETRY_LIMIT = 6;\"; what is imported from there is that"), run.output);
		const programAnswer sides = searched(test, "TIMEOUT|(?:x|MAX_RETRIES)|implements RateProvider", test.folder());
		test.check("each side of a | has its word followed, one note a word", sides.exit == 0
			&& answerWords::hasAll(sides.output, {givenName, "note: RateProvider: ", "2 lines declare RateProvider: "}),
			sides.all());
	}

	void inAnyText(testCase& test) {
		test.write("orders.ts", "import { parseDuration as toMs } from './time';\nexport const every = toMs('5s');\n");
		test.write("notes.md", "The nightly deploy\nfailed at noon, and again at one.\n");
		const programAnswer renamed = searched(test, "parseDuration", test.folder());
		test.check("the forms note reads any text: a TypeScript import under another name", renamed.exit == 0 && renamed.says(
			"1 line gives parseDuration another name: orders.ts:1 \"parseDuration as toMs\""), renamed.all());
		const programAnswer wrapped = searched(test, "deploy failed", test.folder());
		test.check("the forms note reads any text: a phrase wrapped in prose, which no line matches alone", wrapped.exit == 2
			&& text::contains(wrapped.all(), "notes.md:1-2 \"The nightly deploy failed at noon, and again at one.\""),
			wrapped.all());
		const programAnswer plain = searched(test, "every", test.folder());
		test.check("a word with none of the forms gets its matches and no forms note",
			plain.exit == 0 && plain.says("orders.ts:2:") && !plain.says("note: every:"), plain.all());
	}

	const testGroup GROUP("unit", {{"grep forms of an interface's name", ofAnInterface},
		{"grep forms at line ends", atLineEnds}, {"grep forms given to something else", namesGivenToOthers},
		{"grep forms in any text", inAnyText}});
}
