#include "ftApp.h"

#include "argParser.h"
#include "fail.h"
#include "ftReport.h"
#include "process.h"
#include "programVersion.h"
#include "shownPath.h"
#include "unreadTails.h"
#include "wallClock.h"
#include "wording.h"

namespace {
	Strings givenArguments;

	// Commands folded into others: the old name answers with where it went, so old habits are redirected.
	const orderedMap<std::string, std::string> MOVED = {{"open", "ft open moved to ft ps --holding / --deleted"}};

	std::string usageText() {
		std::string usage = "usage: ft <command> [options] [arguments]\n\ncommands:\n";
		for(const std::string& name : ftApp::commandNames()) {
			usage += "  " + text::padRight(name, 10) + " " + ftApp::commandNamed(name)->summary() + "\n";
		}
		return usage + "\nRun 'ft help <command>' or 'ft <command> --help' for details on one command, 'ft --version'\n"
			"for the version.\n"
			"\nALL flags come first: ft <command> [flags] <content/paths>.\n"
			"Option parsing stops at the first non-flag token, so dash-leading\n"
			"content needs no escaping; use -- for content spelled like a flag.\n"
			"Exit codes: 0 matched/changed, 1 error, 2 nothing matched.\n"
			"CRLF files are edited in an LF view and written back with CRLF.\n"
			"replace, rereplace and setlines stream at constant memory, and show\n"
			"sample changes of a file over 16MB instead of a full diff; batch\n"
			"holds the file in memory twice.\n";
	}

	int reportMoved(const std::string& name) {
		console::err("ft: " + MOVED.get(name) + "\n");
		return FT_ERROR;
	}

	bool asksForHelp(const std::string& word) {
		return word == "--help" || word == "-h";
	}

	int showVersion() {
		console::out("ft " + programVersion::text() + "\n");
		return FT_OK;
	}

	int runHelp(const Strings& arguments) {
		if(arguments.empty()) {
			console::out(usageText());
			return FT_OK;
		}
		const std::string& name = arguments[0];
		if(MOVED.has(name)) return reportMoved(name);
		const ftCommand* command = ftApp::commandNamed(name);
		if(command == nullptr) {
			console::err("ft: unknown command '" + name + "'\n");
			return FT_ERROR;
		}
		console::out(command->helpText());
		return FT_OK;
	}

	// A usage error caused by a `--word` the command does not know (taken as an argument, since option parsing
	// stops at the first non-flag) names that word and the command's real flags instead of a bare usage line.
	std::string unknownFlagNote(const ftCommand& command, const Strings& arguments) {
		const Json spec = command.spec();
		const Strings known = argParser::flagSpellings(spec);
		for(const std::string& argument : arguments) {
			if(argument == "--") return "";
			if(!text::startsWith(argument, "--") || text::isOneOf(argument, known)) continue;
			return "  '" + argument + "' is not a flag of ft " + command.name() + "; its flags: "
				+ text::join(" ", argParser::visibleFlags(spec)) + "\n";
		}
		return "";
	}

	int runCommand(ftCommand& command, bool isTool, const Strings& arguments) {
		int exitCode = FT_OK;
		const std::optional<ftError> error = failureOf([&]() {
			exitCode = command.run(arguments);
			if(isTool) ftReport::requireAnswer(command.name());
		});
		if(!error) return exitCode;
		console::err("ft: " + error->message + "\n");
		if(text::startsWith(error->message, "usage:")) console::err(unknownFlagNote(command, arguments));
		return error->exitCode;
	}

	// How the answer is printed: as text, as one JSON object (--records), or as ftReport::printRawRecord() does
	// (--raw-records, for a server of the same build).
	enum class answerForm { text, json, raw };

	const orderedMap<std::string, answerForm> RECORD_FLAGS = {
		{"--records", answerForm::json}, {"--raw-records", answerForm::raw}};

	struct commandCall {
		answerForm form = answerForm::text;
		std::string name;
		Strings arguments;
	};

	// Takes in what ftmcp puts before the command: a flag for a record, --relative-to <dir> for paths printed relative
	// to the call's base.
	commandCall readCall(const Strings& given) {
		commandCall call;
		const std::size_t count = given.size();
		std::size_t next = 0;
		while(next < count && (RECORD_FLAGS.has(given[next]) || given[next] == "--relative-to")) {
			if(RECORD_FLAGS.has(given[next])) {
				call.form = RECORD_FLAGS.get(given[next]);
			} else {
				next++;
				if(next < count) shownPath::relativeTo(given[next]);
			}
			next++;
		}
		if(next >= count) return call;
		call.name = given[next];
		call.arguments.assign(given.begin() + static_cast<std::ptrdiff_t>(next) + 1, given.end());
		return call;
	}

	// Without this the unread rest of a compressed file would look like the end of it.
	void noteUnreadTails() {
		Strings contents;
		for(const auto& [path, format] : unreadTails::taken()) {
			std::string content = "the " + format + " content";
			if(!path.empty()) content += " of " + shownPath::of(path);
			contents.push_back(content);
		}
		if(contents.empty()) return;
		ftReport::reading("not read, as it is not of the same format: what follows " + briefList::of(contents));
	}

	// A tool's notes print after everything else it says, error or not. A record keeps a tool's output apart as it
	// runs and prints it at the end; errors still go to stderr, as they do on the CLI.
	int runTool(ftCommand& command, answerForm form, const Strings& arguments) {
		ftReport::start(form != answerForm::text);
		const int exitCode = runCommand(command, true, arguments);
		noteUnreadTails();
		const std::string unknown = wallClock::unknownTz();
		if(!unknown.empty()) ftReport::reading("TZ names no time zone: '" + unknown + "', so dates are in UTC");
		ftReport::finish();
		if(form == answerForm::json) console::out(ftReport::recordJson(exitCode));
		if(form == answerForm::raw) ftReport::printRawRecord(exitCode);
		return exitCode;
	}
}

int ftApp::main(const Strings& arguments) {
	givenArguments = arguments;
	if(arguments.empty()) {
		console::err(usageText());
		return FT_ERROR;
	}
	const auto [form, name, rest] = readCall(arguments);
	if(name == "help" || asksForHelp(name)) return runHelp(rest);
	// Beside other arguments, or after --, the word is content like any other.
	if(rest.size() == 1 && asksForHelp(rest[0])) return runHelp({name});
	if(name == "--version") return showVersion();
	if(MOVED.has(name)) return reportMoved(name);
	ftCommand* command = commandNamed(name);
	if(command == nullptr) {
		console::err("ft: unknown command '" + name + "'\n\n" + usageText());
		return FT_ERROR;
	}
	// A tool answers through ftReport; ft schema, which only prints the tool table, does not.
	const bool isTool = command->spec()["records"].truthy();
	if(isTool) return runTool(*command, form, rest);
	if(form == answerForm::text) return runCommand(*command, false, rest);
	console::err("ft: " + name + " has no record mode\n");
	return FT_ERROR;
}

const Strings& ftApp::given() {
	return givenArguments;
}
