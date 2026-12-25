#include "diffProgram.h"

#include "files.h"
#include "process.h"

diffProgram::answer diffProgram::compare(const diffTarget& left, const diffTarget& right, const Strings& options,
	const std::function<void(std::string_view)>& takeOutput) {
	Strings command = {"diff"};
	command.insert(command.end(), options.begin(), options.end());
	// Without the -- a name such as -l would be an option.
	command.insert(command.end(), {"--label", left.label, "--label", right.label, "--", left.path, right.path});
	process::result run = process::run({.command = command, .takeOutput = takeOutput});
	if(!run.started) return {"could not start diff: " + files::lastProblem(), ""};
	if(run.exit > 1) return {"diff failed: " + text::trim(run.errors), ""};
	return {"", std::move(run.output)};
}
