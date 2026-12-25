#pragma once
#include "programAnswer.h"
#include "regex.h"
#include "text.h"

#include <algorithm>
#include <map>
#include <string>
#include <utility>
#include <vector>

// The large files of these tests, and the answers worked out from them.
namespace largeTexts {
	// What one thread reads at a time.
	constexpr std::size_t STRETCH_BYTES = 262144;

	inline const std::string CUT = "\u2026 [+";

	// '' for a line that is not there.
	inline std::string lineAt(const Strings& lines, std::size_t index) {
		if(index >= lines.size()) return "";
		return lines[index];
	}

	// So many lines from this one on, fewer where they end.
	inline Strings linesFrom(const Strings& lines, std::size_t first, std::size_t most = text::npos) {
		Strings found;
		for(std::size_t index = first; index < lines.size() && found.size() < most; index++) found.push_back(lines[index]);
		return found;
	}

	// "1023:text" for the lines from first to last, the first line of a file being 1.
	inline Strings numbered(const Strings& lines, std::size_t first, std::size_t last) {
		Strings rows;
		for(std::size_t number = first; number <= last; number++) {
			rows.push_back(std::to_string(number) + ":" + lines[number - 1]);
		}
		return rows;
	}

	// The rows ft tally prints for these values, the most frequent first. No two may come equally often.
	inline Strings tallied(const Strings& values) {
		std::map<std::string, long long> counts;
		for(const std::string& value : values) counts[value]++;
		std::vector<std::pair<long long, std::string>> ranked;
		for(const auto& [value, count] : counts) ranked.emplace_back(count, value);
		std::sort(ranked.rbegin(), ranked.rend());
		Strings rows;
		for(const auto& [count, value] : ranked) rows.push_back(std::to_string(count) + " " + value);
		return rows;
	}

	// The rows below the first line of a tally, with one blank after each count.
	inline Strings countRows(const programAnswer& answer, std::size_t most = text::npos) {
		Strings rows;
		for(const std::string& line : linesFrom(answer.lines(), 1, most)) {
			rows.push_back(regex::replace(R"(~^\s*(\d+)\s+~)", "$1 ", line));
		}
		return rows;
	}

	// A log of 60,000 requests. One line runs over four stretches, and the last has no ending.
	struct requestLog {
		static constexpr std::size_t COUNT = 60000;
		// The place in lines of the long one.
		static constexpr std::size_t LONG = 30000;

		Strings lines;
		Strings statuses;
		std::vector<long long> times;
		// How many requests with status 500 have a number ending in 7.
		long long sevens = 0;

		requestLog() {
			const Strings cycle = {"200", "200", "200", "404", "404", "500"};
			for(std::size_t number = 1; number <= COUNT; number++) {
				const std::string& status = cycle[number % cycle.size()];
				const long long time = static_cast<long long>(number) * 7919 % 100003;
				if(status == "500" && number % 10 == 7) sevens++;
				statuses.push_back(status);
				times.push_back(time);
				lines.push_back("request-" + std::to_string(number) + " status=" + status + " took " + std::to_string(time) + "ms "
					+ text::repeat(".", static_cast<long long>(number % 40)));
			}
			lines[LONG] += text::repeat("long ", STRETCH_BYTES);
			lines[45000] += " took none";
		}

		std::string content() const { return text::join("\n", lines); }
		std::string contentWithCrlf() const { return text::join("\r\n", lines) + "\r\n"; }
	};
}
