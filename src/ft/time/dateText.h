#pragma once
#include "text.h"

#include <optional>
#include <string>
#include <string_view>

// Dates and times as people and programs write them: "2026-12-08T15:42:05.25+01:00", "10/Oct/2000:13:55:36
// -0700", "Tue, 08 Dec 2026 15:42:05 GMT", "@1733670000", "2 hours ago", "last monday", "now -3 days".
namespace dateText {
	struct check {
		// The byte from which the text is no date; nothing for one that can be read.
		std::optional<std::size_t> stoppedAt;
		// "there is no such date" for 2026-02-30, which would roll over into March.
		Strings warnings;
		bool namesZone = false;
	};

	// How far a time may lie from now or from 1970, some 3 billion years: a text that goes further is refused.
	constexpr long long FURTHEST_SECONDS = 100000000000000000;

	check checked(std::string_view text);

	// The zone of a text that holds one and nothing else, as wallClock takes it: "-08:00" for "PST". It is '' for an
	// offset that wallClock has no zone for, as those with seconds.
	std::optional<std::string> zoneAlone(std::string_view text);

	// The epoch second the text means. What it leaves out is taken from now, but a date without a time means midnight.
	// A text that names no zone is read in the one given, '' for the zone ft shows dates in (wallClock.h). In "now UTC"
	// and "today 10pm PST" the zone changes neither now nor which day today is there; PHP and GNU date take the clock of
	// their own zone for one in the zone named. Nothing for a text that checked() stops in or warns of.
	std::optional<long long> epochOf(std::string_view text, long long now, const std::string& zone);
	// The second moment at which the clock shows the time a text writes, where the clocks go back over it; epochOf()
	// answers the first. Nothing for any other text.
	std::optional<long long> repeatedAt(std::string_view text, long long first, const std::string& zone);
	// epochOf() counted from the present and read in the zone ft shows dates in.
	std::optional<long long> epochOf(std::string_view text);
}
