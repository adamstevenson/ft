#include "lostSlashEscape.h"

#include "text.h"

#include <algorithm>
#include <vector>

namespace {
	// A slash is known again by the text after it.
	constexpr std::size_t KNOWN_BY = 4;

	struct slash {
		std::size_t backslashes;
		std::string_view following;
	};

	std::vector<slash> slashesIn(std::string_view text) {
		std::vector<slash> found;
		std::size_t place = text.find('/');
		while(place != text::npos) {
			std::size_t start = place;
			while(start > 0 && text[start - 1] == '\\') start--;
			found.push_back({place - start, text.substr(place, KNOWN_BY)});
			place = text.find('/', place + 1);
		}
		return found;
	}
}

std::string lostSlashEscape::words(const std::string& content, const textEdit& edit) {
	const std::string_view removed = std::string_view(content).substr(edit.offset, edit.length);
	if(!text::contains(removed, "\\/")) return "";
	const std::vector<slash> before = slashesIn(removed);
	for(const slash& written : slashesIn(edit.replacement)) {
		const auto had = [&](std::size_t backslashes) {
			return std::ranges::any_of(before, [&](const slash& each) {
				return each.backslashes == backslashes && each.following == written.following;
			});
		};
		if(!had(written.backslashes + 1) || had(written.backslashes)) continue;
		return "the slash of '" + text::trim(written.following) + "' lost a backslash that stood before it in the replaced "
			"text: \\/ in JSON is a plain slash, and a backslash with a slash is written \\\\/";
	}
	return "";
}
