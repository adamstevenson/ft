#include "clippedLine.h"

#include "regex.h"
#include "wording.h"

#include <algorithm>
#include <vector>

namespace {
	// What stands between two kept stretches of one line.
	const std::string ELISION = " … ";
	// A line is cut after this many bytes, however many matches follow, or after a few windows wider than that.
	constexpr std::size_t MOST_KEPT_BYTES = 65536;
	constexpr std::size_t LEAST_KEPT_CLIPS = 4;

	// The stretches kept of a line: clip bytes either side of each match, those that overlap merged.
	class keptWindows {
	public:
		keptWindows(std::string_view line, std::size_t clip)
			: line(line), clip(clip), left(std::max(MOST_KEPT_BYTES, clip * LEAST_KEPT_CLIPS)) {}

		// Whether all of the window was kept, so that there may be room for more.
		bool keep(std::size_t matchStart, std::size_t matchEnd) {
			const std::size_t start = utf8Text::charStart(line, matchStart - std::min(matchStart, clip));
			if(windows.empty() || start > windows.back().end) windows.push_back({start, start});
			window& last = windows.back();
			const std::size_t wanted = std::max(last.end, std::min(line.size(), matchEnd + clip));
			const std::size_t end = utf8Text::charStart(line, std::min(wanted, last.end + left));
			left -= end - last.end;
			last.end = end;
			return end == utf8Text::charStart(line, wanted);
		}

		// A line that a search takes for matching nothing keeps its start.
		clippedLine cut() {
			if(windows.empty() && line.size() > left) keep(0, 0);
			const std::size_t lost = line.size() - keptBytes();
			if(windows.empty() || lost <= clip) return {std::string(line)};
			return {joined(), static_cast<long long>(lost)};
		}

	private:
		struct window {
			std::size_t start;
			std::size_t end;
		};

		std::string_view line;
		std::size_t clip;
		// How many bytes may still be kept.
		std::size_t left;
		std::vector<window> windows;

		std::size_t keptBytes() const {
			std::size_t kept = 0;
			for(const window& window : windows) kept += window.end - window.start;
			return kept;
		}

		std::string joined() const {
			std::string text;
			for(const window& window : windows) {
				if(!text.empty()) {
					text += ELISION;
				} else if(window.start > 0) {
					text += "…";
				}
				text += line.substr(window.start, window.end - window.start);
			}
			if(windows.back().end < line.size()) text += "…";
			return text;
		}
	};

	bool isShort(std::string_view line, long long clip) {
		return clip == 0 || line.size() <= static_cast<std::size_t>(clip);
	}
}

clippedLine clippedLine::aroundMatches(std::string_view line, const std::string& pattern, long long clip) {
	if(isShort(line, clip)) return {std::string(line)};
	keptWindows windows(line, static_cast<std::size_t>(clip));
	regex::eachSpan(pattern, line, [&](std::size_t start, std::size_t end) { return windows.keep(start, end); });
	return windows.cut();
}

clippedLine clippedLine::aroundSpan(std::string_view line, std::size_t start, std::size_t end, long long clip) {
	if(isShort(line, clip)) return {std::string(line)};
	keptWindows windows(line, static_cast<std::size_t>(clip));
	windows.keep(start, end);
	return windows.cut();
}

clippedLine clippedLine::besideMatch(std::string_view line, long long clip) {
	const std::size_t width = static_cast<std::size_t>(clip) * 2;
	if(clip == 0 || line.size() <= width + static_cast<std::size_t>(clip)) return {std::string(line)};
	return {utf8Text::clipped(line, width), static_cast<long long>(line.size() - utf8Text::charStart(line, width))};
}

std::string clippedLine::mark() const {
	if(removed == 0) return "";
	return "  [clipped " + byteSize::label(removed) + "]";
}
