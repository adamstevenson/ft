#include "diffPrinter.h"

#include "diffProgram.h"
#include "ftReport.h"
#include "regex.h"
#include "text.h"

namespace {
	const std::string NEW_FILE_START = "~\\+(\\d+)~";
	constexpr std::size_t NUMBER_WIDTH = 4;
}

std::string diffPrinter::diff(const std::string& path, const std::string& oldPath, const std::string& newPath) {
	const diffProgram::answer made = diffProgram::compare(
		{path + " (old)", oldPath}, {path + " (new)", newPath}, {"-U1"});
	if(!made.problem.empty()) ftReport::note("there is no diff to show of " + path + ": " + made.problem);
	return made.output;
}

std::string diffPrinter::withNewLineNumbers(const std::string& diff) {
	Strings lines = text::split("\n", diff);
	long long newLine = 0;
	// The lines before the first hunk name the files. In one, +++i; is the line ++i; added.
	bool isInHunk = false;
	for(std::string& line : lines) {
		if(text::startsWith(line, "@@ ")) {
			isInHunk = true;
			const std::optional<regex::match> start = regex::first(NEW_FILE_START, line);
			if(start) newLine = text::toInteger((*start)[1]);
		} else if(!isInHunk) {
			continue;
		} else if(text::startsWith(line, "+") || text::startsWith(line, " ")) {
			line.insert(1, text::padLeft(std::to_string(newLine), NUMBER_WIDTH) + "| ");
			newLine++;
		} else if(text::startsWith(line, "-")) {
			line.insert(1, std::string(NUMBER_WIDTH, ' ') + "| ");
		}
	}
	return text::join("\n", lines);
}
