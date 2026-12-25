#include "argParser.h"
#include "callerFolder.h"
#include "commands.h"
#include "fail.h"
#include "files.h"
#include "ftReport.h"
#include "process.h"
#include "programRun.h"
#include "regex.h"
#include "shellWords.h"
#include "testFormats.h"
#include "wording.h"

#include <algorithm>
#include <cmath>

namespace {
	constexpr int DEFAULT_TIMEOUT = 300;
	constexpr int MAX_TIMEOUT = 3600;
	const std::string USAGE = "usage: ft test [--dir <path>] [--timeout <s>] <file.php [args...] | program [args...]>";
	// Test runners print color and progress bars for a terminal; these ask them for plain text.
	const Strings PLAIN_OUTPUT = {"CI=1", "NO_COLOR=1", "FORCE_COLOR=0"};
	// A php.ini may hide errors; a test file's fatal error must reach the output to be reported.
	const Strings PHP_SHOWS_ERRORS = {"-d", "display_errors=stderr", "-d", "log_errors=0"};

	class testCommand : public ftCommand {
	public:
		std::string name() const override;
		std::string summary() const override;
		std::string helpText() const override;
		Json spec() const override;
		int run(const Strings& arguments) override;
	};

	// What one test run printed, read for its verdict: the counts and failures of the formats that recognise the
	// output, else a crash, else the output's end.
	class testReport {
	public:
		explicit testReport(const programRun::watchedRun& run);

		bool passed() const;
		void write() const;

	private:
		static constexpr std::size_t FAILURES_SHOWN = 25;
		static constexpr std::size_t DETAIL_LINES = 6;
		static constexpr std::size_t CLIP = 200;
		static constexpr std::size_t TAIL_LINES = 20;
		static constexpr std::size_t CRASH_LINES = 8;

		const programRun::watchedRun& run;
		Strings lines;
		std::optional<testTally> tally;
		// Where the line that says the run crashed is, or the end.
		Strings::const_iterator fatalLine;

		static Strings plainLines(const std::string& output);
		std::string verdict() const;
		std::string exitNote() const;
		void writeWhyItExited() const;
		void writeTimedOut() const;
		void writeUnrecognised() const;
		void writeTail() const;
		// The line that says the run crashed, from an offset on, with those that follow it.
		void writeCrash(std::ptrdiff_t from) const;
		static void writeLine(const std::string& line);
		void writeFailures() const;
		static void writeFailure(const testFailure& failure);
	};

	testReport::testReport(const programRun::watchedRun& run) : run(run), lines(plainLines(run.output)),
			tally(testTally::of(lines)) {
		static const std::string FATAL = "~^(PHP )?(Fatal|Parse) error\\b|^Uncaught |^Segmentation fault~";
		fatalLine = std::find_if(lines.cbegin(), lines.cend(), [](const std::string& line) {
			return regex::matches(FATAL, line); });
	}

	bool testReport::passed() const {
		if(run.timedOut || run.exit != 0) return false;
		if(!tally) return fatalLine == lines.cend();
		return tally->failed == 0 && tally->uncounted.empty();
	}

	void testReport::write() const {
		if(run.timedOut) {
			writeTimedOut();
		} else if(!tally) {
			writeUnrecognised();
		} else {
			ftReport::verdict(verdict() + " in " + duration::measured(run.seconds) + exitNote());
			writeFailures();
			if(run.exit != 0 || !tally->uncounted.empty()) writeWhyItExited();
		}
	}

	// For a run that did not pass: a failure listed already says why.
	void testReport::writeWhyItExited() const {
		if(fatalLine != lines.cend()) {
			ftReport::label("the run crashed:\n");
			writeCrash(0);
		} else if(tally->failed == 0) {
			ftReport::label("the last " + std::to_string(TAIL_LINES) + " lines:\n");
			writeTail();
		}
	}

	// The lines without color codes, and of a line a progress bar redrew with \r, its last state.
	Strings testReport::plainLines(const std::string& output) {
		static const std::string ESCAPE_CODE = "~\\e\\[[0-9;?]*[A-Za-z]~";
		const std::string plain = regex::replace(ESCAPE_CODE, "", text::replace("\r\n", "\n", output));
		Strings lines = text::split("\n", text::trimRight(plain, "\n"));
		for(std::string& line : lines) line.erase(0, line.rfind('\r') + 1);
		return lines;
	}

	std::string testReport::verdict() const {
		std::string text = std::to_string(tally->passed) + " passed";
		if(tally->uncounted.empty()) text = "all " + text;
		if(tally->passed + tally->failed == 0) text = "no tests ran";
		if(tally->failed > 0) {
			text = std::to_string(tally->passed) + " passed, " + std::to_string(tally->failed) + " failed";
		}
		if(tally->skipped > 0) text += ", " + std::to_string(tally->skipped) + " skipped";
		return text;
	}

	std::string testReport::exitNote() const {
		if(!tally->uncounted.empty()) {
			return ", but a line tells of failures that are not counted: "
				+ utf8Text::clipped(text::trim(tally->uncounted), CLIP);
		}
		if(tally->failed > 0 || run.exit == 0) return "";
		return ", but the run exited " + std::to_string(run.exit);
	}

	void testReport::writeTimedOut() const {
		std::string limit = duration::measured(run.timeout);
		if(run.timeout == std::floor(run.timeout)) limit = std::to_string(static_cast<long long>(run.timeout)) + "s";
		const std::string sentence = "timed out after " + limit + " and was stopped";
		if(!tally) {
			ftReport::verdict(sentence + "; the last " + std::to_string(TAIL_LINES) + " lines it printed follow");
			writeTail();
			return;
		}
		ftReport::verdict(sentence + "; it had reported " + verdict());
		writeFailures();
	}

	void testReport::writeUnrecognised() const {
		const std::string ran = "exit " + std::to_string(run.exit) + " in " + duration::measured(run.seconds);
		if(fatalLine == lines.cend()) {
			ftReport::verdict(ran + "; no test summary recognized (PHPUnit, TAP, node, jest, vitest, mocha, "
				"\"N passed, N failed\"); the last "
				+ std::to_string(TAIL_LINES) + " lines follow");
			writeTail();
			return;
		}
		const std::string crash = utf8Text::clipped(text::trim(*fatalLine), CLIP);
		ftReport::verdict("crashed before finishing: " + crash + " (" + ran + ")");
		writeCrash(1);
	}

	void testReport::writeCrash(std::ptrdiff_t from) const {
		const auto left = static_cast<std::size_t>(lines.cend() - fatalLine - from);
		std::for_each_n(fatalLine + from, std::min(left, CRASH_LINES), writeLine);
	}

	void testReport::writeTail() const {
		std::for_each(lines.cend() - static_cast<std::ptrdiff_t>(std::min(lines.size(), TAIL_LINES)), lines.cend(),
			writeLine);
	}

	void testReport::writeLine(const std::string& line) {
		ftReport::row(utf8Text::clipped(line, CLIP) + "\n", line + "\n");
	}

	// A failure prints as several rows: its name, marked ✗, then the first lines of its message. A line filter
	// therefore keeps parts of a failure, not whole ones; filter="✗|Expected" keeps each name with its expectation.
	void testReport::writeFailures() const {
		const std::size_t count = tally->failures.size();
		if(tally->failed > 0 && count == 0) {
			ftReport::label("the failures are not itemised; the last " + std::to_string(TAIL_LINES) + " lines:\n");
			writeTail();
			return;
		}
		std::for_each_n(tally->failures.begin(), std::min(count, FAILURES_SHOWN), writeFailure);
		if(count > FAILURES_SHOWN) {
			ftReport::note(quantity::of(count - FAILURES_SHOWN, "more failure", "more failures") + " not shown");
		}
	}

	// Shown: the name and the first lines of its message. Data: the name, a tab, the first line.
	void testReport::writeFailure(const testFailure& failure) {
		// Stack frames and source excerpts say where, not what, so they give way to the message.
		static const std::string NOISE = "~^(at |#\\d+ |>?\\s*\\d+\\s*\\||\\|)~";
		const Strings message = regex::dropped(NOISE, failure.detail);
		const std::size_t count = message.size();
		std::string shown = "✗ " + utf8Text::clipped(failure.name, CLIP) + "\n";
		for(std::size_t index = 0; index < std::min(count, DETAIL_LINES); index++) {
			shown += "    " + utf8Text::clipped(message[index], CLIP) + "\n";
		}
		if(count > DETAIL_LINES) {
			shown += "    … " + quantity::of(count - DETAIL_LINES, "more line", "more lines") + "\n";
		}
		std::string first;
		if(count > 0) first = message[0];
		ftReport::row(shown, text::replace("\t", " ", failure.name) + "\t" + text::replace("\t", " ", first) + "\n");
	}

	// "node --test" given as one word is a program and its arguments; a file whose own name holds a space stays whole.
	Strings commandWords(const Strings& given) {
		const std::string& first = given[0];
		const bool isOneWord = first.find_first_of(text::whitespace) == text::npos;
		if(given.size() > 1 || isOneWord || files::isFile(first)) return given;
		const shellWords line = shellWords::of(first);
		if(line.words.empty()) fail(USAGE);
		if(!line.isPlain()) {
			fail("command is one program and its arguments, run without a shell, and " + line.problem());
		}
		return line.words;
	}

	// The test file's whole path, since the run's working folder may not be the caller's; '' for another program.
	std::string scriptOf(const std::string& given) {
		if(!text::endsWith(given, ".php")) return "";
		if(!files::isFile(given)) fail("no test file " + given);
		return files::resolved(given).value_or(given);
	}

	// Stops for a file or folder that is there and is no program. What is not there is for the caller to say.
	void refuseUnrunnable(const std::string& path, const std::string& given) {
		if(files::isFolder(path)) fail(given + " is a folder, not a test file or a program");
		if(!files::exists(path)) return;
		fail(given + " is no .php test file and cannot be run itself; name the program that runs it, as in command="
			+ Json(Strings{"python3", given}).plain());
	}

	// A program as it is started from the folder of the run: ./run.sh and vendor/bin/phpunit are files in there.
	std::string programIn(const std::string& folder, const std::string& given) {
		const bool isRelative = text::contains(given, "/") && !text::startsWith(given, "/");
		if(!isRelative) {
			if(!process::find(given).empty()) return given;
			if(!text::startsWith(given, "/")) fail("no program '" + given + "' on PATH");
			refuseUnrunnable(given, given);
			fail("no test file or program " + given);
		}
		const std::string program = files::resolved(folder).value_or(folder) + "/" + given;
		if(!process::find(program).empty()) return program;
		refuseUnrunnable(program, given);
		fail("no program '" + given + "' in " + folder);
	}

	// A test file runs with php and its arguments; anything else is a program on PATH or in the folder.
	Strings commandFor(const std::string& script, const Strings& given, const std::string& folder) {
		if(script.empty()) {
			Strings command = given;
			command[0] = programIn(folder, given[0]);
			return command;
		}
		Strings command = {programIn(folder, "php")};
		command.insert(command.end(), PHP_SHOWS_ERRORS.begin(), PHP_SHOWS_ERRORS.end());
		command.push_back(script);
		command.insert(command.end(), given.begin() + 1, given.end());
		return command;
	}

	std::string folderFor(const flagValues& flags, const std::string& script) {
		std::string folder = flags.text("--dir");
		if(folder.empty() && !script.empty()) folder = files::folderOf(script);
		if(folder.empty()) folder = callerFolder::path();
		if(!files::isFolder(folder)) fail("dir " + folder + " is not a folder");
		return folder;
	}

	double timeoutOf(const flagValues& flags) {
		const std::string given = flags.text("--timeout", std::to_string(DEFAULT_TIMEOUT));
		const double timeout = text::toReal(given);
		if(!text::isNumeric(given) || timeout <= 0 || timeout > MAX_TIMEOUT) {
			fail("--timeout takes 1 to " + std::to_string(MAX_TIMEOUT) + " seconds, not " + given);
		}
		return timeout;
	}
}

commands::Made commands::test() {
	return std::make_unique<testCommand>();
}

std::string testCommand::name() const {
	return "test";
}

std::string testCommand::summary() const {
	return "run a test suite: one verdict sentence, then only the failures";
}

std::string testCommand::helpText() const {
	return USAGE + "\n\n"
		"Runs a .php test file with this php, or a program with its arguments (no shell), in --dir\n"
		"(default: the file's folder, else the caller's base or the current folder), where a\n"
		"program such as ./run.sh is looked for too. Prints one verdict sentence, then each failure\n"
		"with its message, clipped. Reads PHPUnit, TAP, node --test, jest, vitest, mocha and\n"
		"plain lines (FAIL: name — detail, FAIL [suite] name, N passed, M failed), and adds up several\n"
		"runs; other output gives the exit code and the last 20 lines.\n"
		"Exit 0 when the suite passed, 2 when it did not, 1 for misuse.\n\n"
		+ argParser::optionsHelp(spec());
}

Json testCommand::spec() const {
	return Json::object({
		{"tool", "test"},
		{"input", nullptr},
		{"data", "test name, first message line"},
		{"examples", Json::list({
			Json::object({{"args", Json::list({"{dir}/tests/passing.php"})}, {"expect", "result"}}),
		})},
		{"description", "Run a test suite, get the verdict: \"412 passed, 3 failed in 18.6s\" or the crash line, "
			"then only the failures. Reads PHPUnit, \"N passed, N failed\", TAP, node --test, jest, vitest, mocha; "
			"else the exit code and last 20 lines. Exit 0 passed, 2 not. file=\"tests.php\" or"
			" command=[\"npm\",\"test\"]."},
		{"params", Json::object({
			{"file", Json::object({{"type", "string"}, {"cli", "positional"}, {"path", true},
				{"description", "A .php test file"}})},
			{"command", Json::object({{"type", "array"}, {"cli", "positional"},
				{"description", "A program and its arguments (after file: its arguments)"}})},
			{"dir", Json::object({{"type", "string"}, {"cli", "--dir"}, {"placeholder", "path"}, {"path", true},
				{"description", "Folder to run in (default: the file's, else base)"}})},
			{"timeout", Json::object({{"type", "number"}, {"cli", "--timeout"}, {"placeholder", "s"},
				{"default", DEFAULT_TIMEOUT},
				{"description", "Seconds (default 300)"}})},
		})},
		{"requiredOneOf", Json::list({"file", "command"})},
		{"okExits", Json::list({FT_OK, FT_NO_MATCH})},
		{"records", true},
	});
}

int testCommand::run(const Strings& arguments) {
	const auto [flags, positional] = argParser::parseSpec(spec(), arguments);
	if(positional.empty()) fail(USAGE);
	const Strings given = commandWords(positional);
	const std::string script = scriptOf(given[0]);
	const std::string folder = folderFor(flags, script);
	const Strings command = commandFor(script, given, folder);
	const programRun::watchedRun run = programRun::watched(command, folder, timeoutOf(flags), PLAIN_OUTPUT);
	const testReport report(run);
	report.write();
	if(report.passed()) return FT_OK;
	return FT_NO_MATCH;
}
