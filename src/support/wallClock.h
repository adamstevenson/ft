#pragma once
#include "text.h"

#include <optional>
#include <string>
#include <string_view>

// The time of day in any zone. A zone is a name from the system's time zone files ("America/New_York"),
// an offset ("+02:00") or '' for the one ft shows dates in: FT_ZONE, else this machine's own (TZ, else
// /etc/localtime). FT_ZONE may also hold a rule as POSIX writes one for TZ; one that is no zone is an error once a
// date is shown in it.
namespace wallClock {
	struct moment {
		long long year = 1970;
		int month = 1;
		int day = 1;
		int hour = 0;
		int minute = 0;
		int second = 0;
		// 0 is Sunday.
		int weekday = 4;
		int yearDay = 0;
		// Seconds east of UTC.
		int offset = 0;
		// "EST", "UTC", or "+04" where the zone has no letters.
		std::string abbreviation;
	};

	long long now();
	double preciseNow();
	void sleep(double seconds);

	// Has the C library in a zone while it lives. at() sees to that for each date, for which the library reads the file
	// of the zone each time; with one of these around many dates it reads it once. It changes TZ, so no program is to
	// be started meanwhile.
	class keptZone {
	public:
		explicit keptZone(const std::string& zone = "");
		~keptZone();
		keptZone(const keptZone&) = delete;
		keptZone& operator=(const keptZone&) = delete;

	private:
		bool isChanged = false;
		std::optional<std::string> previous;
	};

	moment at(long long epoch, const std::string& zone = "");
	// The epoch second at which a clock in the zone shows this. Days and hours past their range carry over,
	// and a time that a clock change skips counts on past it.
	long long epochOf(long long year, int month, int day, int hour, int minute, int second, const std::string& zone = "");

	// The letters d j D l N w z m n M F Y x y H G h g i s A a c T P O e U; a backslash before one keeps it as text.
	// x is the year as ISO 8601 has it, Y with a + past 9999.
	std::string format(std::string_view pattern, long long epoch, const std::string& zone = "");

	bool isZone(const std::string& name);
	// The zone that is so many seconds east of UTC: "+05:30" for 19800, "-00:44:30" for -2670.
	// isZone() knows only those of whole minutes.
	std::string offsetZone(int seconds);
	// Whether it is a zone written out for TZ as POSIX has it, such as "EST5EDT,M3.2.0,M11.1.0".
	bool isRule(const std::string& zone);
	// The current zone names, less the old ones ("US/Eastern"), in byte order.
	Strings zoneNames();
	// These, the old ones and every other the system has a file for. The files are read once, by the first call.
	const Strings& allZoneNames();
	// The zone ft shows dates in: that of FT_ZONE, else machineZone().
	std::string localZone();
	// The zone of this machine's own clock: TZ, else the one its localtime file links to or is a copy of, UTC when it
	// has none. The path of a file that belongs to no named zone is answered as it is, which at() takes as a zone.
	std::string machineZone(const std::string& localtime = "/etc/localtime");
	// What TZ holds when a date or the machine's zone was asked of it and it names no zone, '' otherwise. Such dates are
	// in UTC, as in every program that uses the C library.
	std::string unknownTz();

	// Days from 1970-01-01 to a date of the Gregorian calendar.
	long long daysBefore(long long year, int month, int day);
}
