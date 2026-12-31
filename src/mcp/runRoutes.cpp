#include "runRoutes.h"

#include "cappedRun.h"
#include "fileFormats.h"
#include "files.h"
#include "json.h"
#include "process.h"
#include "procTable.h"
#include "programTools.h"
#include "regex.h"
#include "shellWords.h"
#include "toolMentions.h"

namespace {
	// Programs ft_run is sometimes handed as its file.
	const Strings PROGRAMS = {"node", "npm", "npx", "python", "python3", "deno", "bun"};

	// A command that runs a test suite, which ft_test reads into counts.
	const std::string TEST_COMMANDS =
		R"re(~^(node --test|npm (run )?test|npx (jest|vitest|mocha)|python3? -m (pytest|unittest)|pytest)\b~)re";
	const std::string OPEN_TAG = R"re(~^\s*<\?php\b~)re";

	// The longest command line that a refusal gives back.
	constexpr std::size_t MOST_REPEATED = 120;

	// The seconds php gets to check code before the run.
	constexpr double CHECK_TIMEOUT = 30;
	const std::string EXEC_LEAD = "ft_exec: ";

	// Whether php says that the code is not PHP. When its check does not start or end in time that is not known.
	bool isRefusedByPhp(const std::string& code) {
		const process::result checked = process::run({
			.command = {cappedRun::onPath("ft_run", "php"), "-n", "-l"},
			.input = "<?php " + runRoutes::withoutOpenTag(code),
			.timeout = CHECK_TIMEOUT,
			.stop = procTable::stopTree,
			.leadsGroup = true,
		});
		return checked.started && !checked.timedOut && checked.exit != 0;
	}

	bool parsesAs(const fileFormat& format, const std::string& code) {
		return format.syntax().problemIn("code." + format.extensions()[0], code).empty();
	}

	// What is said of a plain command line: the call of ft_exec, or why ft_exec refuses it, which names the ft tool that
	// does its job.
	std::string adviceFor(const std::string& line, const std::string& base) {
		std::string refusal = programExec::refusal(Json::object({{"command", line}, {"base", base}}));
		if(refusal.empty()) return toolMentions::advice(": ft_exec command=" + Json(line).plain());
		if(text::startsWith(refusal, EXEC_LEAD)) refusal.erase(0, EXEC_LEAD.size());
		return toolMentions::advice(": " + refusal);
	}
}

std::string runRoutes::withoutOpenTag(const std::string& code) {
	return regex::replace(OPEN_TAG, "", code);
}

Strings runRoutes::forFile(const std::string& file) {
	const std::string name = files::nameOf(file);
	if(text::isOneOf(name, PROGRAMS)) return {file};
	const std::string program = fileFormats::of(name, "").runner().program;
	if(program.empty()) return {};
	return {program, file};
}

Strings runRoutes::forCode(const std::string& code) {
	for(const auto& format : fileFormats::all()) {
		const scriptRunner runner = format->runner();
		if(runner.codeTell.empty() || !regex::matches(runner.codeTell, code)) continue;
		if(!isRefusedByPhp(code)) return {};
		if(parsesAs(*format, code)) return {runner.program, runner.codeFlag, code};
	}
	return {};
}

std::string runRoutes::commandLineProblem(const std::string& code, const std::string& base) {
	const std::string line = text::trim(code);
	const std::string first = line.substr(0, line.find_first_of(text::whitespace));
	if((first != "cd" && !programExec::isListed(first)) || !isRefusedByPhp(code)) return "";
	const std::string problem = "ft_run: code is PHP, and this is a command line";
	if(first != "cd" && line.size() <= MOST_REPEATED && shellWords::of(line).isPlain()) {
		return problem + adviceFor(line, base);
	}
	return problem + toolMentions::advice(": ft_exec runs one program, in the folder base names")
		+ programExec::shellRoutes("; ");
}

std::string runRoutes::note(const Strings& command) {
	const std::string ran = "ft_run runs PHP, so this ran as ft_exec command=" + Json(command[0]).plain();
	if(!regex::matches(TEST_COMMANDS, text::join(" ", command))) return ran;
	return ran + toolMentions::advice("; its pass/fail counts: ft_test command=" + Json(command).plain());
}
