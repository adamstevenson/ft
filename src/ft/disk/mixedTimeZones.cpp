#include "mixedTimeZones.h"

#include "regex.h"
#include "shownPath.h"
#include "text.h"
#include "toolMentions.h"

namespace {
	const std::string STAMP = "~\\b\\d{4}-\\d{2}-\\d{2}[T ]\\d{2}:\\d{2}(?::\\d{2})?(?:\\.\\d+)?\\s?"
		"(Z|[+-]\\d{2}:?\\d{2}|[A-Z][a-z]+/[A-Za-z_]+(?:/[A-Za-z_]+)?)?(?![\\w:])~";
	constexpr std::size_t SHOWN_ZONES = 5;

	// Each zone once, in the order met.
	Strings zonesIn(std::string_view content) {
		Strings zones;
		std::size_t from = 0;
		while(const auto stamp = regex::first(STAMP, content, from)) {
			std::string zone = (*stamp)[1];
			if(zone.empty()) zone = "no zone";
			if(!text::isOneOf(zone, zones)) zones.push_back(zone);
			from = stamp->end();
		}
		return zones;
	}
}

std::string mixedTimeZones::note(const std::string& path, std::string_view content) {
	const Strings zones = zonesIn(content);
	const std::size_t count = zones.size();
	if(count < 2) return "";
	std::string shown = text::join(", ", zones);
	if(count > SHOWN_ZONES) shown = text::join(", ", Strings(zones.begin(), zones.begin() + SHOWN_ZONES)) + ", ...";
	return shownPath::of(path) + ": its times are written in " + std::to_string(count) + " zones (" + shown + ")"
		+ toolMentions::advice("; ft_time at=\"<a time as written>\" zones=[\"<zone>\"] gives it in that zone with its"
			" daylight-saving name, and to=\"<another, as written>\" the seconds between two")
		+ "; a time converted or subtracted by hand is how answers go wrong across a daylight-saving change";
}
