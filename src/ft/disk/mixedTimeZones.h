#pragma once
#include <string>
#include <string_view>

// Times in one file written in several zones get converted and subtracted by hand, and the hand slips
// across a daylight-saving change; the note names ft_time, which does both.
class mixedTimeZones {
public:
	// "events.log: its times are written in 4 zones (Z, +01:00, -0600, America/Chicago); ...", '' for one zone.
	static std::string note(const std::string& path, std::string_view content);
};
