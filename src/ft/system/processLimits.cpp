#include "processLimits.h"

#include "procTable.h"
#include "regex.h"
#include "toolMentions.h"

#include <algorithm>

namespace {
	const std::string LIMIT_LINE = "~^Max (.+?)\\s{2,}(\\S+)\\s+(\\S+)\\s*(\\S*)\\s*$~";

	std::string valueWords(const std::string& value, const std::string& unit) {
		if(unit.empty() || value == processLimits::UNLIMITED) return value;
		return value + " " + unit;
	}
}

std::optional<std::vector<processLimits::limit>> processLimits::of(long long pid) {
	const std::optional<std::string> listed = procTable::content(pid, "limits");
	if(!listed) return std::nullopt;
	std::vector<limit> limits;
	for(const std::string& line : text::split("\n", *listed)) {
		const std::optional<regex::match> found = regex::first(LIMIT_LINE, line);
		if(found) limits.push_back({(*found)[1], (*found)[2], (*found)[3], (*found)[4]});
	}
	return limits;
}

std::string processLimits::detailFact(long long pid, long long parent) {
	if(parent <= 0) return "";
	const std::optional<std::vector<limit>> own = of(pid);
	const std::optional<std::vector<limit>> inherited = of(parent);
	if(!own || !inherited) return "";
	Strings changed;
	for(const limit& limit : *own) {
		if(std::find(inherited->begin(), inherited->end(), limit) != inherited->end()) continue;
		changed.push_back(limit.name + " soft " + valueWords(limit.soft, limit.unit)
			+ ", hard " + valueWords(limit.hard, limit.unit));
	}
	if(changed.empty()) return "";
	return "limits " + text::join("; ", changed) + ", not its parent's"
		+ toolMentions::advice(" (ft_limits pid=" + std::to_string(pid) + ")");
}
