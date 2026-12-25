#include "toolMentions.h"

#include "regex.h"

#include <algorithm>
#include <iterator>

namespace {
	// ft_git_status is one name, and not ft_git with more behind it.
	const std::string MENTION = R"re(~(?:\bft[_ ]|\btool:\\?")([a-z]+(?:_[a-z]+)*)~)re";

	Strings& hiddenTools() {
		static Strings hidden;
		return hidden;
	}
}

void toolMentions::hide(const Strings& tools) {
	hiddenTools() = tools;
}

bool toolMentions::isHidden(const std::string& tool) {
	return text::isOneOf(tool, hiddenTools());
}

std::string toolMentions::advice(const std::string& text) {
	if(hiddenTools().empty()) return text;
	const std::vector<regex::match> mentions = regex::all(MENTION, text);
	const auto namesHidden = [](const regex::match& mention) { return isHidden(mention[1]); };
	if(std::any_of(mentions.begin(), mentions.end(), namesHidden)) return "";
	return text;
}

std::string toolMentions::advice(const std::string& lead, const std::string& separator, const Strings& parts) {
	Strings left;
	std::copy_if(parts.begin(), parts.end(), std::back_inserter(left),
		[](const std::string& part) { return !advice(part).empty(); });
	if(left.empty()) return "";
	return lead + text::join(separator, left);
}

Strings toolMentions::shown(const Strings& tools) {
	Strings left;
	std::copy_if(tools.begin(), tools.end(), std::back_inserter(left),
		[](const std::string& tool) { return !isHidden(tool); });
	return left;
}
