#include "runRoutes.h"

#include "cappedRun.h"
#include "fileFormats.h"
#include "files.h"
#include "json.h"
#include "process.h"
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

	bool parsesAsPhp(const std::string& code) {
		const process::result checked = process::run({
			.command = {cappedRun::onPath("ft_run", "php"), "-n", "-l"},
			.input = "<?php " + runRoutes::withoutOpenTag(code),
		});
		return checked.exit == 0;
	}

	bool parsesAs(const fileFormat& format, const std::string& code) {
		return format.syntax().problemIn("code." + format.extensions()[0], code).empty();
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
		if(parsesAsPhp(code)) return {};
		if(parsesAs(*format, code)) return {runner.program, runner.codeFlag, code};
	}
	return {};
}

std::string runRoutes::commandLineProblem(const std::string& code) {
	const std::string line = text::trim(code);
	const std::string first = line.substr(0, line.find_first_of(text::whitespace));
	if((first != "cd" && !programExec::isListed(first)) || parsesAsPhp(code)) return "";
	const std::string problem = "ft_run: code is PHP, and this is a command line";
	if(first != "cd" && line.size() <= MOST_REPEATED && shellWords::of(line).isPlain()) {
		return problem + toolMentions::advice(": ft_exec command=" + Json(line).plain());
	}
	return problem + toolMentions::advice(": ft_exec runs one program, in the folder base names")
		+ programExec::shellRoutes("; ");
}

std::string runRoutes::note(const Strings& command) {
	const std::string ran = "ft_run runs PHP, so this ran as ft_exec command=" + Json(command[0]).plain();
	if(!regex::matches(TEST_COMMANDS, text::join(" ", command))) return ran;
	return ran + toolMentions::advice("; its pass/fail counts: ft_test command=" + Json(command).plain());
}
