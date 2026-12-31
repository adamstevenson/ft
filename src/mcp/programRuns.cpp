#include "programRuns.h"

#include "regex.h"
#include "wording.h"

#include <algorithm>
#include <mutex>
#include <unordered_map>

namespace {
	constexpr std::size_t SHOWN_WIDTH = 60;
	constexpr std::size_t MOST_EARLIER = 8;
	const std::string SUCCESS = "exit 0";

	// The first word is left out, as one program may be written several ways: relative to a base, or whole.
	std::string keyOf(const programRuns::run& run) {
		std::string key = run.program;
		const std::size_t count = run.words.size();
		for(std::size_t at = 1; at < count; at++) key += '\0' + run.words[at];
		return key;
	}

	// Adds how this run ended, and gives how each run of the program before it did, the oldest first. A server serves one
	// session, so the runs of its process are the session's; those that end at once are counted one after the other.
	Strings endingsBefore(const programRuns::run& run, const std::string& ending) {
		static std::mutex guard;
		static std::unordered_map<std::string, Strings> endings;
		const std::string key = keyOf(run);
		const std::lock_guard<std::mutex> lock(guard);
		Strings& known = endings[key];
		const Strings before = known;
		known.push_back(ending);
		return before;
	}

	// "exit 75" of "exit 75 (0.04s, timeout 60s)".
	std::string endingIn(const std::string& status) {
		return status.substr(0, status.find(" ("));
	}

	// "; before it: exit 75, exit 0", or '' when every earlier run succeeded.
	std::string earlierWords(const Strings& earlier) {
		if(std::ranges::all_of(earlier, [](const std::string& ending) { return ending == SUCCESS; })) return "";
		const std::size_t skipped = earlier.size() - std::min(earlier.size(), MOST_EARLIER);
		const Strings shown(earlier.begin() + static_cast<std::ptrdiff_t>(skipped), earlier.end());
		std::string words = "; before it: ";
		if(skipped > 0) words += std::to_string(skipped) + " more, then ";
		return words + text::join(", ", shown);
	}

	std::string shown(const Strings& words) {
		return utf8Text::clipped(regex::replace("~\\s+~", " ", text::join(" ", words)), SHOWN_WIDTH);
	}
}

void programRuns::number(ftResult& result, const run& run, const Json& arguments) {
	const Strings earlier = endingsBefore(run, endingIn(result.verdict));
	const Json& input = arguments["stdin"];
	if(!input.isNull() && input != Json("")) return;
	result.sessionRun = static_cast<long long>(earlier.size()) + 1;
	if(earlier.empty()) return;
	result.verdict += " - run " + std::to_string(result.sessionRun) + " of " + shown(run.words) + " in this session"
		+ earlierWords(earlier);
}
