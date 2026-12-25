#include "zoneLookup.h"

#include "fail.h"
#include "ftSettings.h"
#include "regex.h"
#include "wallClock.h"

#include <cstdlib>

namespace {
	constexpr std::size_t SUGGESTIONS = 3;
	const Strings UTC_NAMES = {"UTC", "Etc/UTC", "Etc/Universal", "Universal", "Etc/Zulu", "Zulu", "Etc/UCT", "UCT",
		"UTC0"};
}

std::string zoneLookup::shownZone() {
	if(std::getenv("FT_ZONE") != nullptr) return wallClock::localZone();
	const std::string settled = ftSettings::current().zone();
	if(!settled.empty()) return settled;
	return machineName();
}

std::string zoneLookup::named(const std::string& name) {
	const std::string canonical = canonicalName(name);
	if(canonical.empty()) refuse(name);
	return canonical;
}

void zoneLookup::refuse(const std::string& name) {
	fail("unknown time zone '" + name + "'" + suggestion(name)
		+ "; give a tz database name such as America/New_York, Europe/London or UTC");
}

std::string zoneLookup::canonicalName(const std::string& name) {
	// Listing the zones reads every zone file, so a name that is right as it stands is not looked for there.
	const bool mayBeSpelledSo = !name.empty() && name[0] >= 'A' && name[0] <= 'Z';
	if(mayBeSpelledSo && wallClock::isZone(name)) return name;
	const std::string wanted = text::lower(name);
	for(const std::string& zone : wallClock::allZoneNames()) {
		if(text::lower(zone) == wanted) return zone;
	}
	return "";
}

bool zoneLookup::isUtc(const std::string& name) {
	return text::isOneOf(name, UTC_NAMES);
}

std::string zoneLookup::machineName() {
	return wallClock::machineZone();
}

// " (did you mean America/New_York?)" for "new york": the names that contain what was given.
std::string zoneLookup::suggestion(const std::string& name) {
	const std::string needle = text::replace(" ", "_", text::trim(name));
	if(needle.empty()) return "";
	Strings close = regex::kept("~" + regex::quoted(needle) + "~i", wallClock::zoneNames());
	if(close.empty()) return "";
	if(close.size() > SUGGESTIONS) close.resize(SUGGESTIONS);
	return " (did you mean " + text::join(", ", close) + "?)";
}
