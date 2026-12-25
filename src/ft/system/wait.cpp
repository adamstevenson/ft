#include "argParser.h"
#include "commands.h"
#include "fail.h"
#include "ftReport.h"
#include "fullProgram.h"
#include "numbers.h"
#include "socketTable.h"
#include "waitCondition.h"
#include "wallClock.h"
#include "wording.h"

#include <algorithm>

namespace {
	// The flags that each name one condition; a call gives exactly one.
	const Strings CONDITIONS = {"--file", "--gone", "--change", "--port", "--port-free", "--pid",
		"--process", "--process-gone", "--line",
		"--http"};
	// The conditions that are read from /proc.
	const Strings READING_PROC = {"--port", "--port-free", "--pid", "--process", "--process-gone"};

	struct secondsRange {
		double usual;
		double least;
		double most;
	};

	constexpr secondsRange TIMEOUT = {30, 0, 600};
	constexpr secondsRange INTERVAL = {0.2, 0.05, 10};

	double secondsFrom(const flagValues& flags, const std::string& flag, const secondsRange& range) {
		if(!flags.has(flag)) return range.usual;
		return givenSeconds::from(flags.text(flag), flag, range.least, range.most);
	}

	// A file with a line to find in it is one condition. Measured: Haiku 4.5 gave a log and the line it waited for this
	// way, was told that the log exists, and counted its ERROR lines before the last of them were written.
	bool isLineOfFile(const flagValues& flags) {
		return flags.has("--line") && flags.has("--file") && !flags.has("--in");
	}

	// file beside line, or beside change or in with the same path, says which file is meant; it is no condition of its
	// own.
	bool isFileOfAnother(const flagValues& flags) {
		if(isLineOfFile(flags)) return true;
		for(const std::string flag : {"--change", "--in"}) {
			if(flags.has(flag) && flags.text("--file") == flags.text(flag)) return true;
		}
		return false;
	}

	// The flag of the one condition the call gives, with what belongs to it.
	std::string conditionFlag(const flagValues& flags) {
		Strings given;
		for(const std::string& flag : CONDITIONS) {
			if(flags.has(flag) && (flag != "--file" || !isFileOfAnother(flags))) given.push_back(flag);
		}
		if(flags.has("--in") && !flags.has("--line")) fail("--in needs --line, the pattern to wait for in that file");
		if(given.empty()) fail("ft wait needs one condition: " + text::join(", ", CONDITIONS));
		if(given.size() > 1) {
			fail("ft wait takes one condition, not " + text::join(" and ", given) + " together; make a call for each");
		}
		if(flags.has("--line") && !flags.has("--in") && !isLineOfFile(flags)) fail("--line needs --in, the file to read");
		if(flags.has("--from-start") && !flags.has("--line")) fail("--from-start belongs with --line");
		if(flags.has("--status") && !flags.has("--http")) fail("--status belongs with --http");
		return given[0];
	}

	// The condition with its state at the start.
	waitCondition::Made conditionFrom(const flagValues& flags, double timeout) {
		const std::string flag = conditionFlag(flags);
		const std::string value = flags.text(flag);
		if(isLineOfFile(flags)) return waitCondition::lineAnywhereIn(flags.text("--file"), value);
		if(text::isOneOf(flag, READING_PROC)) procTable::requireProc("wait " + flag);
		if(flag == "--http") {
			fullProgram::require();
			return waitCondition::httpAnswers(value, flags.integer("--status"), timeout);
		}
		if(flag == "--file") return waitCondition::pathAppears(value);
		if(flag == "--gone") return waitCondition::pathGone(value);
		if(flag == "--change") return waitCondition::pathChanges(value);
		if(flag == "--port") return waitCondition::portListens(positiveNumber::from(value, flag, socketTable::HIGHEST_PORT));
		if(flag == "--port-free") {
			return waitCondition::portFrees(positiveNumber::from(value, flag, socketTable::HIGHEST_PORT));
		}
		if(flag == "--pid") return waitCondition::pidExits(positiveNumber::from(value, flag, procTable::HIGHEST_PID));
		if(flag == "--process") return waitCondition::processAppears(value);
		if(flag == "--process-gone") return waitCondition::processGone(value);
		if(flags.has("--from-start")) return waitCondition::lineAnywhereIn(flags.text("--in"), value);
		return waitCondition::lineAddedTo(flags.text("--in"), value);
	}

	class waitCommand : public ftCommand {
	public:
		std::string name() const override;
		std::string summary() const override;
		std::string helpText() const override;
		Json spec() const override;
		int run(const Strings& arguments) override;
	};
}

commands::Made commands::wait() {
	return std::make_unique<waitCommand>();
}

std::string waitCommand::name() const {
	return "wait";
}

std::string waitCommand::summary() const {
	return "wait for one condition (a file, port, process or log line) and say what happened";
}

std::string waitCommand::helpText() const {
	return "usage: ft wait <one condition> [--timeout <seconds>] [--interval <seconds>]\n\n"
		"Checks the condition every interval until it holds or the timeout passes, in place of a\n"
		"sleep or poll loop. Met: exit 0 and 'met after 2.3s: ' with what happened. Timed out:\n"
		"exit 2 and 'timed out after 30s: ' with the state at the end.\n\n"
		"--line with --file in place of --in waits for the line anywhere in that file, old lines too.\n\n"
		+ argParser::optionsHelp(spec());
}

Json waitCommand::spec() const {
	return Json::object({
		{"tool", "wait"},
		{"input", nullptr},
		{"data", "outcome, seconds, what happened"},
		{"examples", Json::list({Json::object({{"args", Json::list({"--file", "{dir}/notes.txt"})}, {"expect", "result"}})})},
		{"description", "Wait for ONE condition, in place of sleep and polling loops: "
			"a file appears, is gone or changes; a port listens or "
			"frees; a pid exits; a process appears or is gone; a line appears in a file; a URL answers. "
			"Met: exit 0 with what happened; "
			"timed out: exit 2 with the state now."},
		{"params", Json::object({
			{"file", Json::object({{"type", "string"}, {"cli", "--file"}, {"placeholder", "path"}, {"path", true},
				{"description", "Path appears"}})},
			{"gone", Json::object({{"type", "string"}, {"cli", "--gone"}, {"placeholder", "path"}, {"path", true},
				{"description", "Path disappears"}})},
			{"change", Json::object({{"type", "string"}, {"cli", "--change"}, {"placeholder", "path"}, {"path", true},
				{"description", "Path changes"}})},
			{"port", Json::object({{"type", "integer"}, {"cli", "--port"}, {"placeholder", "n"},
				{"description", "Port listens"}})},
			{"port_free", Json::object({{"type", "integer"}, {"cli", "--port-free"}, {"placeholder", "n"},
				{"description", "Port stops listening"}})},
			{"pid", Json::object({{"type", "integer"}, {"cli", "--pid"}, {"placeholder", "n"},
				{"description", "Process exits"}})},
			{"process", Json::object({{"type", "string"}, {"cli", "--process"}, {"placeholder", "re"},
				{"description", "A command line matches PCRE"}})},
			{"process_gone", Json::object({{"type", "string"}, {"cli", "--process-gone"}, {"placeholder", "re"},
				{"description", "No command line matches PCRE"}})},
			{"line", Json::object({{"type", "string"}, {"cli", "--line"}, {"placeholder", "re"},
				{"description", "A line matching PCRE is added to in"}})},
			{"in", Json::object({{"type", "string"}, {"cli", "--in"}, {"placeholder", "path"}, {"path", true},
				{"description", "The file for line"}})},
			{"from_start", Json::object({{"type", "boolean"}, {"cli", "--from-start"},
				{"description", "line also reads old lines"}})},
			{"http", Json::object({{"type", "string"}, {"cli", "--http"}, {"placeholder", "url"},
				{"description", "URL answers 2xx/3xx"}})},
			{"status", Json::object({{"type", "integer"}, {"cli", "--status"}, {"placeholder", "code"}, {"terse", true},
				{"description", "For http"}})},
			{"timeout", Json::object({{"type", "number"}, {"cli", "--timeout"}, {"placeholder", "seconds"},
				{"default", static_cast<int>(TIMEOUT.usual)}, {"description", "Seconds (default 30, max 600)"}})},
			{"interval", Json::object({{"type", "number"}, {"cli", "--interval"}, {"placeholder", "seconds"}, {"mcp", false},
				{"description", "Seconds between checks (default 0.2)"}})},
		})},
		{"synonyms", Json::object({{"pattern", "line"}})},
		{"fileFlags", Json::list({"change", "gone", "in"})},
		{"okExits", Json::list({FT_OK, FT_NO_MATCH})},
		{"records", true},
	});
}

int waitCommand::run(const Strings& arguments) {
	const parsedArguments parsed = argParser::parseSpec(spec(), arguments);
	if(!parsed.positional.empty()) fail("usage: ft wait <one condition flag> [--timeout <seconds>]");
	const double timeout = secondsFrom(parsed.flags, "--timeout", TIMEOUT);
	const double interval = secondsFrom(parsed.flags, "--interval", INTERVAL);
	const waitCondition::Made condition = conditionFrom(parsed.flags, timeout);
	const double started = wallClock::preciseNow();
	while(!condition->isMet()) {
		const double remaining = timeout - (wallClock::preciseNow() - started);
		if(remaining <= 0) {
			const std::string pending = condition->pendingText();
			ftReport::verdict("timed out after " + numbers::shown(timeout) + "s: " + pending);
			ftReport::row("", "timed out\t" + numbers::shown(timeout) + "\t" + pending + "\n");
			return FT_NO_MATCH;
		}
		wallClock::sleep(std::min(interval, remaining));
	}
	const double seconds = wallClock::preciseNow() - started;
	const std::string met = condition->metText();
	ftReport::verdict("met after " + duration::measured(seconds) + ": " + met);
	ftReport::row("", "met\t" + numbers::roundedText(seconds, 2) + "\t" + met + "\n");
	ftReport::label(condition->artifact());
	return FT_OK;
}
