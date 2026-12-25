// Every ft tool held to the one output shape of src/ft/core/ftReport.h, driven by the examples its spec() declares.
// Each example runs in text mode and in record mode, against files and services of conformanceFixtures.
#include "conformanceFixtures.h"
#include "files.h"
#include "process.h"
#include "regex.h"
#include "testCase.h"
#include "testEnvironment.h"

#include <algorithm>
#include <map>
#include <set>

namespace {
	constexpr std::size_t PARTS = 12;
	constexpr std::size_t BUDGET = 900;
	// Tools still over the budget, each held to the size it reached when the shared parameters lost their per-tool
	// descriptions (2026-12-10), so it can shrink but never grow.
	const std::map<std::string, std::size_t> EARLIER_SIZES = {{"ft_batch", 1738}, {"ft_show", 1648}, {"ft_grep", 1606},
		{"ft_ls", 1093}, {"ft_tally", 990}, {"ft_ps", 1122}, {"ft_replace", 1113}, {"ft_wait", 1198}, {"ft_http", 1494}};
	const Strings INPUT_PARAMETERS = {"stdin", "file", "files", "paths"};
	const Strings EXPECTATIONS = {"result", "noResult"};
	const std::string NOTE_PREFIX = "note: ";
	constexpr int EXIT_ERROR = 1;
	constexpr int EXIT_NO_RESULT = 2;
	// A search that found nothing may show a label and the first two lines of its input under its sentence.
	constexpr std::size_t MOST_SAMPLE_LINES = 3;

	Strings linesOf(const std::string& text) {
		if(text.empty()) return {};
		return text::split("\n", text::trimRight(text, "\n"));
	}

	bool isNote(const std::string& line) {
		return text::startsWith(line, NOTE_PREFIX);
	}

	// Without what is a run's own: a pid, a port, how long it took, a random name in hex.
	std::string masked(const std::string& text) {
		// A snapshot id ends in random hex that may hold no digit at all ("beef"), which the rule for names in hex leaves
		// alone, so the whole id is masked first.
		std::string left = regex::replace(R"(~\b\d{8}-\d{6}-[0-9a-f]{4}\b~)", "id", text);
		left = regex::replace(R"(~\b(?=[0-9a-f]*\d)[0-9a-f]{4,}\b~)", "x", left);
		left = regex::replace(R"(~\d+(?:\.\d+)?(?:B|KB|MB|GB|TB)?~)", "0", left);
		return regex::replace("~ +~", " ", left);
	}

	// How many fields a data record has: "path, bytes, mtime ISO; with count: path, count" declares three, as the clause
	// before the first semicolon names those of the default record. A clause that ends in "..." declares a number that
	// varies by call (a table's selected columns), 0 here: every line then has the same.
	std::size_t declaredFields(const std::string& declaration) {
		const std::string clause = text::trim(text::split(";", declaration)[0]);
		if(text::endsWith(clause, "...")) return 0;
		return text::split(",", clause).size();
	}

	// An example run in text mode and in record mode.
	struct exampleRun {
		programAnswer text;
		programAnswer recorded;
		Json record;

		bool isAlike() const {
			const std::string output = record["output"].text();
			return text.output == output || masked(text.output) == masked(output);
		}
	};

	// The rules, one check each, for one tool at a time.
	class conformanceRules {
	public:
		explicit conformanceRules(testCase& test) : test(test), fixtures(test), scratch(test.newFolder()) {}

		void checkTool(const Json& tool) {
			if(!checkDeclarations(tool)) return;
			checkBudget(tool);
			int number = 0;
			for(const Json& example : tool["examples"].items()) {
				number++;
				if(!canRun(example)) continue;
				checkExample(tool, tool["name"].text() + " example " + std::to_string(number), example);
			}
		}

	private:
		testCase& test;
		conformanceFixtures fixtures;
		std::string scratch;
		int runs = 0;

		bool check(const std::string& label, bool holds, const std::string& detail) {
			test.check("conformance " + label, holds, detail);
			return holds;
		}

		static bool canRun(const Json& example) {
			const Strings arguments = example["args"].texts();
			const bool takesPhp = std::ranges::find(arguments, conformanceFixtures::PHP_TEST) != arguments.end();
			return !takesPhp || !process::find("php").empty();
		}

		bool checkDeclarations(const Json& tool) {
			const std::string name = tool["name"].text();
			const Json& input = tool["input"];
			const Json& examples = tool["examples"];
			const bool isInputDeclared = tool.has("input") && (input.isNull() || (input.isText()
				&& text::isOneOf(input.text(), INPUT_PARAMETERS) && !tool["inputSchema"]["properties"][input.text()].isNull()));
			bool areExamplesDeclared = examples.isList() && examples.size() >= 1 && examples.size() <= 2;
			for(const Json& example : examples.items()) {
				if(!example["args"].isList() || !text::isOneOf(example["expect"].text(), EXPECTATIONS)) areExamplesDeclared = false;
			}
			const bool declaresRecords = check(name + ": spec declares records", tool["records"] == Json(true),
				tool["records"].plain());
			const bool declaresInput = check(name + ": spec declares input as null or a stdin/file/files/paths param",
				isInputDeclared, input.plain());
			const bool declaresData = check(name + ": spec declares data, the fields of a data record",
				tool["data"].isText() && !text::trim(tool["data"].text()).empty(), tool["data"].plain());
			const bool declaresExamples = check(name + ": spec declares 1-2 examples, each {args, expect: result|noResult}",
				areExamplesDeclared, examples.plain());
			return declaresRecords && declaresInput && declaresData && declaresExamples;
		}

		// Measured as the mcp suite measures what is served: description plus compact inputSchema.
		void checkBudget(const Json& tool) {
			const std::string name = tool["name"].text();
			std::size_t budget = BUDGET;
			const auto earlier = EARLIER_SIZES.find(name);
			if(earlier != EARLIER_SIZES.end()) budget = earlier->second;
			const std::size_t size = tool["description"].text().size() + tool["inputSchema"].plain().size();
			check(name + ": description and schema within " + std::to_string(budget) + " bytes", size <= budget,
				std::to_string(size) + " bytes");
		}

		void checkExample(const Json& tool, const std::string& label, const Json& example) {
			const exampleRun ran = runBothWays(tool["command"].text(), example);
			if(!check(label + ": record mode prints one JSON record", ran.record.isObject(), ran.recorded.all())) return;
			check(label + ": record output is the text-mode stdout", ran.isAlike(),
				"text: " + ran.text.output + " | record: " + ran.record["output"].text());
			if(example["expect"].text() == "noResult") {
				checkNoResult(label, ran);
			} else {
				checkResult(tool, label, ran);
			}
		}

		// Runs that differ are done again, as the machine may have changed between the two: its largest programs, which
		// ft mem lists, come and go with the tests beside this one.
		exampleRun runBothWays(const std::string& command, const Json& example) {
			constexpr int MOST_TRIES = 4;
			exampleRun ran;
			for(int attempt = 0; attempt < MOST_TRIES; attempt++) {
				ran.text = run({command}, example);
				ran.recorded = run({"--records", command}, example);
				ran.record = ran.recorded.json();
				if(ran.isAlike()) break;
			}
			return ran;
		}

		// Each run has a state of its own (tail cursors, snapshots, jobs), so both runs of an example find the world as
		// the first one did.
		programAnswer run(Strings arguments, const Json& example) {
			Strings needs = example["needs"].texts();
			if(example["needs"].isText()) needs = {example["needs"].text()};
			const conformanceFixtures::replacements values = fixtures.prepare(needs);
			for(const Json& argument : example["args"].items()) arguments.push_back(filledIn(argument.text(), values));
			runs++;
			testEnvironment::set("XDG_STATE_HOME", scratch + "/state-" + std::to_string(runs));
			return test.ft(arguments, {.input = filledIn(example["stdin"].text(), values)});
		}

		static std::string filledIn(std::string text, const conformanceFixtures::replacements& values) {
			for(const auto& [placeholder, value] : values) text = text::replace(placeholder, value, text);
			return text;
		}

		void checkNoResult(const std::string& label, const exampleRun& ran) {
			const Json& record = ran.record;
			check(label + ": noResult exits 2", ran.text.exit == EXIT_NO_RESULT && record["exit"] == Json(EXIT_NO_RESULT),
				"exit " + std::to_string(ran.text.exit) + ": " + ran.text.all());
			const std::string sentence = record["verdict"].text();
			std::string sample;
			for(const Json& line : record["sample"].items()) sample += line.text() + "\n";
			check(label + ": the noResult sentence is the only line, save for a sample of the input under it",
				record["noResult"] == Json(true) && !sentence.empty() && record["output"] == Json(sentence + "\n" + sample)
				&& record["sample"].size() <= MOST_SAMPLE_LINES && record["data"] == Json("") && record["notes"].size() == 0,
				record.plain());
		}

		void checkResult(const Json& tool, const std::string& label, const exampleRun& ran) {
			const Json& record = ran.record;
			Json okExits = tool["okExits"];
			if(okExits.isNull()) okExits = Json::list({0});
			const Json::List& allowed = okExits.items();
			const bool isAnswered = ran.text.exit != EXIT_ERROR && !record["noResult"].truthy()
				&& std::ranges::find(allowed, Json(ran.text.exit)) != allowed.end();
			if(!check(label + ": answers with a result", isAnswered,
				"exit " + std::to_string(ran.text.exit) + ": " + ran.text.all())) return;
			const std::string verdict = record["verdict"].text();
			const std::string output = record["output"].text();
			check(label + ": first line is the verdict",
				!verdict.empty() && output.substr(0, output.find('\n')) == verdict, output);
			checkData(tool, label, record);
			checkNotesLast(label, record);
			checkFiles(label, record["files"]);
			if(record["data"] != Json("")) checkPiping(label, record["data"].text());
		}

		// Data lines are records: no verdict, note or terminal escape among them, each ending in a newline, and each with
		// the declared number of fields parted by tabs.
		void checkData(const Json& tool, const std::string& label, const Json& record) {
			const std::string data = record["data"].text();
			const Strings notes = record["notes"].texts();
			bool isClean = !text::contains(data, "\x1B") && (data.empty() || data.back() == '\n');
			std::set<std::size_t> fieldCounts;
			for(const std::string& line : linesOf(data)) {
				if(line == record["verdict"].text() || text::isOneOf(line, notes) || isNote(line)) isClean = false;
				fieldCounts.insert(static_cast<std::size_t>(text::countOf(line, "\t")) + 1);
			}
			check(label + ": data holds no verdict, note, label or escape", isClean, data);
			const std::string declaration = tool["data"].text();
			const std::size_t fields = declaredFields(declaration);
			bool isCounted = fieldCounts.size() <= 1;
			if(fields > 0) isCounted = fieldCounts.empty() || fieldCounts == std::set<std::size_t>{fields};
			check(label + ": every data line has the declared fields (" + declaration + ")", isCounted, data);
		}

		void checkNotesLast(const std::string& label, const Json& record) {
			Strings expected;
			for(const std::string& note : record["notes"].texts()) expected.push_back(NOTE_PREFIX + note);
			const Strings lines = linesOf(record["output"].text());
			bool areLast = lines.size() >= expected.size();
			if(areLast) {
				const auto firstNote = lines.end() - static_cast<std::ptrdiff_t>(expected.size());
				areLast = std::equal(firstNote, lines.end(), expected.begin()) && std::none_of(lines.begin(), firstNote, isNote);
			}
			check(label + ": notes come after the last row", areLast, record["output"].text());
		}

		void checkFiles(const std::string& label, const Json& named) {
			const Json::List& given = named.items();
			const bool areThere = named.isList() && std::ranges::all_of(given, [](const Json& file) {
				return file.isText() && text::startsWith(file.text(), "/") && files::exists(file.text());
			});
			check(label + ": every file named is absolute and exists", areThere, named.plain());
		}

		// The data, piped on as ft_pipe hands it to the next step: grep passes every line through as it was, and tally
		// counts one value a line.
		void checkPiping(const std::string& label, const std::string& data) {
			const std::string piped = scratch + "/piped.txt";
			test.write(piped, data);
			const programAnswer found = test.ft({"--records", "grep", "--no-tag", "^", piped});
			check(label + ": its data piped to grep comes through as data", found.json()["data"] == Json(data), found.all());
			const programAnswer tallied = test.ft({"--records", "tally", piped});
			const Json tally = tallied.json();
			long long counted = 0;
			for(const std::string& row : linesOf(tally["data"].text())) counted += text::toInteger(row);
			const Strings values = linesOf(data);
			const auto expected = std::ranges::count_if(values,
				[](const std::string& line) { return !text::trim(line).empty(); });
			check(label + ": its data piped to tally counts one value per line", counted == expected, tallied.all());
		}
	};

	Json servedTools(const testCase& test) {
		return test.ft({"schema"}).json();
	}

	void listOfTools(testCase& test) {
		const Json tools = servedTools(test);
		test.check("conformance: ft schema lists the tools", tools.isList() && tools.size() > 0, tools.plain());
	}

	// Every tool falls to one of the parts by its place in the list, one that is added later too.
	void checkPart(testCase& test, std::size_t part) {
		const Json tools = servedTools(test);
		conformanceRules rules(test);
		const std::size_t count = tools.size();
		for(std::size_t place = part; place < count; place += PARTS) rules.checkTool(tools.at(place));
	}

	std::vector<listedTest> tests() {
		std::vector<listedTest> listed = {{"the list of tools", listOfTools}};
		for(std::size_t part = 0; part < PARTS; part++) {
			listed.push_back({"tools, part " + std::to_string(part + 1) + " of " + std::to_string(PARTS),
				[part](testCase& test) { checkPart(test, part); }});
		}
		return listed;
	}

	const testGroup GROUP("conformance", tests());
}
