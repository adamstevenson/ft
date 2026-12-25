#pragma once
#include <string>

// Time zones by the names the tz database gives them.
class zoneLookup {
public:
	// The user's own zone, shown beside UTC when no zones are named: FT_ZONE, else the zone of the settings file, else
	// the machine's. It may be a rule or a path, as machineName() may.
	static std::string shownZone();
	// The tz database spelling of a zone name given in any case; an unknown name is an error.
	static std::string named(const std::string& name);
	// The same, '' for a name the database does not hold.
	static std::string canonicalName(const std::string& name);
	[[noreturn]] static void refuse(const std::string& name);
	static bool isUtc(const std::string& name);
	// The zone `date` uses, as TZ gives it: a name, a rule as POSIX writes one, or the path of a file
	// that belongs to no named zone.
	static std::string machineName();

private:
	static std::string suggestion(const std::string& name);
};
