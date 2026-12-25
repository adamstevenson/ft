#include "fencedPassages.h"

#include "lineBlock.h"

namespace {
	constexpr std::size_t LEAST_WIDTH = 3;

	// The ` or ~ characters a line starts with past its indentation.
	std::string_view fenceOf(std::string_view line) {
		line.remove_prefix(lineShape::indentOf(line));
		if(line.empty() || (line[0] != '`' && line[0] != '~')) return "";
		return line.substr(0, text::leadingRun(line, line.substr(0, 1)));
	}
}

bool fencedPassages::holds(std::string_view line) {
	const std::string_view run = fenceOf(line);
	if(run.size() < LEAST_WIDTH) return mark != '\0';
	const std::string_view rest = line.substr(lineShape::indentOf(line) + run.size());
	if(mark != '\0') {
		if(isClosedBy(run, rest)) mark = '\0';
		return true;
	}
	// ```words``` is code inside a line.
	if(run[0] == '`' && text::contains(rest, "`")) return false;
	mark = run[0];
	width = run.size();
	return true;
}

bool fencedPassages::isClosedBy(std::string_view run, std::string_view rest) const {
	return run[0] == mark && run.size() >= width && lineShape::isBlank(rest);
}
