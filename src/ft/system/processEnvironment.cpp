#include "processEnvironment.h"

#include "procTable.h"
#include "secretMask.h"
#include "toolMentions.h"
#include "wording.h"

#include <algorithm>

std::optional<processEnvironment::Variables> processEnvironment::of(long long pid) {
	const std::optional<std::string> block = procTable::content(pid, "environ");
	if(!block) return std::nullopt;
	Variables variables;
	for(const std::string& entry : text::split(std::string_view("\0", 1), *block)) {
		const std::size_t equals = entry.find('=');
		if(equals != text::npos) variables[entry.substr(0, equals)] = entry.substr(equals + 1);
	}
	return variables;
}

std::size_t processEnvironment::secretsIn(const Variables& variables) {
	return static_cast<std::size_t>(std::count_if(variables.begin(), variables.end(), [](const auto& variable) {
		return secretMask::hides(variable.first, variable.second);
	}));
}

std::string processEnvironment::detailFact(long long pid) {
	const std::optional<Variables> variables = of(pid);
	if(!variables) return "environment unreadable: " + procTable::unreadableReason(pid);
	return "environment " + quantity::of(variables->size(), "variable", "variables") + ", "
		+ std::to_string(secretsIn(*variables)) + " secret-shaped"
		+ toolMentions::advice(" (ft_env pid=" + std::to_string(pid) + ")");
}
