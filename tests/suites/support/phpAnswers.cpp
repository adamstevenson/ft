// The functions of src/support that stand in for PHP's, over the answers PHP 8.5 gave: tests/fixtures/phpAnswers.jsonl
// has a line for each, {"call": [function, argument...], "answer": ...}.
#include "encoding.h"
#include "files.h"
#include "hash.h"
#include "numbers.h"
#include "process.h"
#include "regex.h"
#include "testCase.h"
#include "wallClock.h"

#include <map>

namespace {
	using Arguments = Json::List;

	Json matchTexts(const regex::match& match) {
		Strings texts;
		for(const regex::group& group : match.groups) texts.push_back(group.text);
		return texts;
	}

	Json allMatches(const Arguments& given) {
		Json found = Json::list();
		for(const regex::match& match : regex::all(given[1].text(), given[2].text())) found.push(matchTexts(match));
		return found;
	}

	Json firstMatch(const Arguments& given) {
		const std::optional<regex::match> found = regex::first(given[1].text(), given[2].text());
		if(!found) return Json::list();
		return matchTexts(*found);
	}

	Json encodedAgain(const Arguments& given) {
		const Json::Parsed parsed = Json::parse(given[1].text());
		if(!parsed.isValid()) return "invalid";
		return parsed.value.encoded({.pretty = given[2].truthy()}).value_or("not encodable");
	}

	Json epochOf(const Arguments& given) {
		const auto number = [&given](std::size_t index) { return static_cast<int>(given[index].integer()); };
		return wallClock::epochOf(number(1), number(2), number(3), number(4), number(5), number(6), given[7].text());
	}

	// The bytes are compared as hex, since JSON cannot carry them.
	Json scrubbedLatin(const Arguments& given) {
		const std::optional<std::string> latin = encoding::converted(given[1].text(), "ISO-8859-1", "UTF-8");
		return hash::hexOf(encoding::scrubbed(latin.value_or("")));
	}

	const std::map<std::string, std::function<Json(const Arguments&)>>& standIns() {
		static const std::map<std::string, std::function<Json(const Arguments&)>> functions = {
			{"trim", [](const Arguments& given) { return text::trim(given[1].text()); }},
			{"wrap", [](const Arguments& given) {
				return text::wrap(given[1].text(), static_cast<std::size_t>(given[2].integer()));
			}},
			{"part", [](const Arguments& given) { return text::part(given[1].text(), given[2].integer(), given[3].integer()); }},
			{"split", [](const Arguments& given) { return text::split(given[1].text(), given[2].text(), given[3].integer()); }},
			{"toInteger", [](const Arguments& given) { return text::toInteger(given[1].text()); }},
			{"isNumeric", [](const Arguments& given) { return text::isNumeric(given[1].text()); }},
			{"similar", [](const Arguments& given) {
				return numbers::shown(text::similarPercent(given[1].text(), given[2].text()));
			}},
			{"quotedForShell", [](const Arguments& given) { return text::shellQuoted(given[1].text()); }},
			{"shown", [](const Arguments& given) { return numbers::shown(text::toReal(given[1].text())); }},
			{"exact", [](const Arguments& given) { return numbers::exact(text::toReal(given[1].text())); }},
			{"rounded", [](const Arguments& given) {
				return numbers::roundedText(text::toReal(given[1].text()), static_cast<int>(given[2].integer()));
			}},
			{"grouped", [](const Arguments& given) {
				return numbers::grouped(text::toReal(given[1].text()), static_cast<int>(given[2].integer()));
			}},
			{"match", firstMatch},
			{"matchAll", allMatches},
			{"regexReplace", [](const Arguments& given) {
				return regex::replace(given[1].text(), given[2].text(), given[3].text(), given[4].integer());
			}},
			{"regexSplit", [](const Arguments& given) {
				return regex::split(given[1].text(), given[2].text(), given[3].integer(), !given[4].truthy());
			}},
			{"regexQuoted", [](const Arguments& given) { return regex::quoted(given[1].text()); }},
			{"regexProblem", [](const Arguments& given) { return regex::problem(given[1].text()); }},
			{"json", encodedAgain},
			{"characters", [](const Arguments& given) { return encoding::length(given[1].text()); }},
			{"folderOf", [](const Arguments& given) { return files::folderOf(given[1].text()); }},
			{"nameOf", [](const Arguments& given) { return files::nameOf(given[1].text()); }},
			{"stemOf", [](const Arguments& given) { return files::stemOf(given[1].text()); }},
			{"extensionOf", [](const Arguments& given) { return files::extensionOf(given[1].text()); }},
			{"date", [](const Arguments& given) {
				return wallClock::format(given[1].text(), given[2].integer(), given[3].text());
			}},
			{"epochOf", epochOf},
			{"hash", [](const Arguments& given) { return hash::ofText(given[2].text(), given[1].text()); }},
			{"scrubbed", scrubbedLatin},
			{"converted", [](const Arguments& given) {
				return hash::hexOf(encoding::converted(given[1].text(), given[2].text(), "UTF-8").value_or(""));
			}},
		};
		return functions;
	}

	void answersOfPhp(testCase& test) {
		const std::string root = files::folderOf(files::folderOf(process::ownPath()));
		const std::string path = root + "/tests/fixtures/phpAnswers.jsonl";
		const std::optional<std::string> recorded = files::read(path);
		if(!recorded) test.stop("cannot read " + path + ": " + files::lastProblem());
		for(const std::string& line : text::split("\n", text::trim(*recorded))) {
			const Json answer = Json::parse(line, 1024).value;
			const Json& call = answer["call"];
			const auto function = standIns().find(call.at(0).text());
			if(function == standIns().end()) test.stop("no function for " + line);
			test.same(call.plain(), function->second(call.items()), answer["answer"]);
		}
	}

	void pathsBelow(testCase& test) {
		const std::vector<Strings> cases = {{"/a", "/a/b/c", "b/c"}, {"/a/", "/a/b", "b"}, {"/", "/a", "a"},
			{"/a", "/ab", ""}, {"/a", "/a", ""}, {"", "/a", ""}, {"/a", "/a/", ""}};
		for(const Strings& paths : cases) {
			test.same("what " + paths[1] + " is below " + paths[0], files::below(paths[0], paths[1]), paths[2]);
		}
	}

	void valuesInOrder(testCase& test) {
		const std::vector<Strings> pairs = {{"9", "10"}, {"10", "10.txt"}, {"2", "10.txt"}, {"a", "b"}};
		for(const Strings& pair : pairs) {
			test.check(pair[0] + " comes before " + pair[1], text::compareValues(pair[0], pair[1]) < 0);
			test.check(pair[1] + " does not come before " + pair[0], text::compareValues(pair[1], pair[0]) >= 0);
		}
	}

	void hardMatches(testCase& test) {
		// A match the engine gives up on without machine code is tried with it, whatever was read before.
		const std::string hardLine = text::repeat("var a=b(c,d);if(e){f(\"g\":\"h\")}", 30) + "foo(bar);baz;";
		const std::optional<regex::match> found = regex::first("~\\w+=\\w+\\(.*\\).*\\{.*\\}.*zzz|foo\\(~", hardLine);
		test.check("a line that takes many steps", found && (*found)[0] == "foo(");
		// Each round of the group takes stack, which one of a megabyte had too little of.
		const std::string quoted = "\"" + std::string(1000000, 'x') + "\"";
		const std::optional<regex::match> whole = regex::first(R"(~"(?:[^"\\]|\\.)*"~)", quoted);
		test.check("a string of a megabyte", whole && (*whole)[0] == quoted);
	}

	void programInput(testCase& test) {
		const auto shell = [](const std::string& line, const std::string& input) {
			return process::run({.command = {"/bin/sh", "-c", line}, .input = input}).output;
		};
		test.same("a program reads its input", shell("cat; echo done", "given"), "givendone\n");
		// tr takes away the spaces that wc puts before its count on BSD and macOS.
		test.same("more than a pipe holds", shell("wc -c | tr -d \" \"", std::string(300000, 'x')), "300000\n");
	}

	const testGroup GROUP("support", {{"answers of PHP", answersOfPhp}, {"paths below", pathsBelow},
		{"values in order", valuesInOrder}, {"hard matches", hardMatches}, {"program input", programInput}});
}
