#include "wallClock.h"

#include "fail.h"
#include "files.h"
#include "process.h"
#include "regex.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <ctime>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <thread>

namespace {
	constexpr long long DAY_SECONDS = 86400;
	// The calendar repeats itself after this long, to the weekday.
	constexpr long long CYCLE_YEARS = 400;
	constexpr long long CYCLE_SECONDS = 146097 * DAY_SECONDS;
	// No place on earth is further from UTC, nor has an hour more minutes.
	constexpr long long MOST_OFFSET_HOURS = 14;
	constexpr long long MOST_OFFSET_MINUTES = 59;
	const std::string OFFSET = "~^[+-](\\d{1,2})(?::?(\\d\\d))?\\z~";
	// A zone written out for TZ, as POSIX has it: "EST5EDT,M3.2.0,M11.1.0", "<+03>-3".
	const std::string RULE_NAME = "(?:[a-z]{3,}|<[a-z\\d+-]+>)";
	const std::string RULE_OFFSET = "[+-]?\\d{1,3}(?::\\d\\d){0,2}";
	const std::string ZONE_RULE = "~^" + RULE_NAME + RULE_OFFSET + "(?:" + RULE_NAME + "(?:" + RULE_OFFSET
		+ ")?(?:,[a-z\\d.:/+-]+){0,2})?\\z~i";
	const std::string ZONE_MARKER = "zoneinfo/";
	const Strings ZONE_FOLDERS = {"/usr/share/zoneinfo", "/var/db/timezone/zoneinfo", "/usr/lib/zoneinfo"};
	const Strings MONTHS = {"January", "February", "March", "April", "May", "June",
		"July", "August", "September", "October", "November",
		"December"};
	const Strings WEEKDAYS = {"Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"};

	// Whoever reads or changes TZ, asks the C library for a date or uses what is kept of the zones has it, as no copy of
	// this process may be made in the middle of that.
	using zonesHeld = std::unique_lock<std::recursive_mutex>;

	std::string zoneFolder() {
		for(const std::string& folder : ZONE_FOLDERS) {
			if(files::isFolder(folder)) return folder;
		}
		return ZONE_FOLDERS[0];
	}

	bool holdsZone(const std::string& name) {
		if(name.empty() || name[0] == '/' || text::contains(name, "..")) return false;
		return files::readPart(zoneFolder() + "/" + name, 0, 4) == "TZif";
	}

	// The old names ("US/Eastern") and the zone each stands for. Some systems, Debian among them, keep no files for
	// them and list them only here.
	const std::map<std::string, std::string>& oldNames() {
		const zonesHeld held(process::sharedState());
		static const std::map<std::string, std::string> links = []() {
			std::map<std::string, std::string> listed;
			const std::string rules = files::read(zoneFolder() + "/tzdata.zi").value_or("");
			for(const std::string& line : text::split("\n", rules)) {
				if(!text::startsWith(line, "L ")) continue;
				const Strings columns = text::split(" ", line);
				if(columns.size() == 3) listed[columns[2]] = columns[1];
			}
			return listed;
		}();
		return links;
	}

	// Each name the system has a file for. posix and right hold a copy of all the others.
	Strings filedNames() {
		const std::string root = zoneFolder();
		Strings names;
		Strings folders = {""};
		while(!folders.empty()) {
			const std::string inside = folders.back();
			folders.pop_back();
			for(const std::string& entry : files::names(root + "/" + inside).value_or(Strings())) {
				const std::string name = inside + entry;
				const bool isCopyOfAll = name == "posix" || name == "right";
				if(files::isFolder(root + "/" + name) && !isCopyOfAll) folders.push_back(name + "/");
				if(entry[0] >= 'A' && entry[0] <= 'Z' && holdsZone(name)) names.push_back(name);
			}
		}
		return names;
	}

	// The name of the zone whose file the path is or leads to; '' for a file that is none of the system's zones. A link's
	// own words come before the file they lead to, which may be a link to a zone of another name.
	std::string zoneOfFile(const std::string& path) {
		const Strings paths = {path, files::linkTarget(path).value_or(""), files::resolved(path).value_or("")};
		for(const std::string& named : paths) {
			const std::size_t marker = named.find(ZONE_MARKER);
			if(marker == text::npos) continue;
			const std::string name = text::trimLeft(named.substr(marker + ZONE_MARKER.size()), "/");
			if(wallClock::isZone(name)) return name;
		}
		return "";
	}

	// The zone of the file the C library reads where TZ is not set: its name, else its path. The library shows UTC for a
	// file that is missing or holds no zone.
	std::string zoneOfLocaltime(const std::string& path) {
		const std::string name = zoneOfFile(path);
		if(!name.empty()) return name;
		const std::optional<std::string> bytes = files::read(path);
		if(!bytes || !text::startsWith(*bytes, "TZif")) return "UTC";
		if(bytes == files::read(zoneFolder() + "/UTC")) return "UTC";
		return path;
	}

	// The name the system has a file for; the given name when it has none.
	std::string filedName(const std::string& zone) {
		const zonesHeld held(process::sharedState());
		static std::map<std::string, std::string> known;
		const auto found = known.find(zone);
		if(found != known.end()) return found->second;
		std::string name = zone;
		if(!holdsZone(zone) && oldNames().contains(zone)) name = oldNames().at(zone);
		known[zone] = name;
		return name;
	}

	// The seconds of "+02:00", "-0530" or "+7"; nothing for a zone that is a name, or that no clock can be in.
	std::optional<int> fixedOffset(const std::string& zone) {
		if(zone.empty() || (zone[0] != '+' && zone[0] != '-')) return std::nullopt;
		const std::optional<regex::match> parts = regex::first(OFFSET, zone);
		if(!parts) return std::nullopt;
		const long long hours = text::toInteger((*parts)[1]);
		const long long minutes = text::toInteger((*parts)[2]);
		if(hours > MOST_OFFSET_HOURS || minutes > MOST_OFFSET_MINUTES) return std::nullopt;
		const int seconds = static_cast<int>(hours * 3600 + minutes * 60);
		if(zone[0] == '-') return -seconds;
		return seconds;
	}

	std::string offsetText(int offset, const std::string& separator) {
		char sign = '+';
		if(offset < 0) sign = '-';
		const int minutes = std::abs(offset) / 60;
		const int seconds = std::abs(offset) % 60;
		const std::string written = text::format("%c%02d%s%02d", sign, minutes / 60, separator.c_str(), minutes % 60);
		if(seconds == 0) return written;
		return written + separator + text::format("%02d", seconds);
	}

	// A moment read off the calendar cycle before or after 1970, as many years off as given. The C library holds no year
	// past an int, and in these two cycles a zone has the rules it has in every one further off.
	struct nearMoment {
		long long epoch;
		long long yearsOff;
	};

	nearMoment broughtNear(long long epoch) {
		const long long cycles = epoch / CYCLE_SECONDS;
		const long long cyclesOff = cycles - std::clamp(cycles, -1LL, 1LL);
		return {epoch - cyclesOff * CYCLE_SECONDS, cyclesOff * CYCLE_YEARS};
	}

	wallClock::moment fromTm(const std::tm& broken, long long yearsOff) {
		wallClock::moment moment;
		moment.year = broken.tm_year + 1900 + yearsOff;
		moment.month = broken.tm_mon + 1;
		moment.day = broken.tm_mday;
		moment.hour = broken.tm_hour;
		moment.minute = broken.tm_min;
		moment.second = broken.tm_sec;
		moment.weekday = broken.tm_wday;
		moment.yearDay = broken.tm_yday;
		return moment;
	}

	wallClock::moment inUtc(long long epoch, int offset) {
		const nearMoment near = broughtNear(epoch);
		const std::time_t shifted = static_cast<std::time_t>(near.epoch + offset);
		std::tm broken = {};
		// This has the same lock inside the C library as a date in a zone.
		zonesHeld held(process::sharedState());
		::gmtime_r(&shifted, &broken);
		held.unlock();
		wallClock::moment moment = fromTm(broken, near.yearsOff);
		moment.offset = offset;
		moment.abbreviation = "UTC";
		if(offset != 0) moment.abbreviation = wallClock::offsetZone(offset);
		return moment;
	}

	std::string yearText(long long year) {
		std::string sign;
		if(year < 0) sign = "-";
		return sign + text::format("%04lld", std::llabs(year));
	}

	std::string isoYear(long long year) {
		if(year <= 9999) return yearText(year);
		return "+" + yearText(year);
	}

	int hourOfTwelve(int hour) {
		if(hour % 12 == 0) return 12;
		return hour % 12;
	}

	// The C library shows UTC for a name it does not know, which nobody would notice. Each value is looked up once.
	std::string requiredZone(const std::string& zone) {
		const zonesHeld held(process::sharedState());
		static std::string known;
		if(zone == known) return zone;
		if(!wallClock::isZone(zone) && !wallClock::isRule(zone)) {
			fail("FT_ZONE names no time zone: '" + zone
				+ "'; give a tz database name such as America/New_York, or an offset such as +02:00");
		}
		known = zone;
		return zone;
	}

	std::string chosenZone() {
		const zonesHeld held(process::sharedState());
		const char* chosen = std::getenv("FT_ZONE");
		if(chosen == nullptr) return "";
		return requiredZone(chosen);
	}

	std::atomic<bool> isTzAsked = false;

	// An offset such as +02:00 is a zone for ft alone, and the C library knows none of that form.
	bool namesZone(const std::string& tz) {
		const std::string zone = text::trimLeft(tz, ":");
		if(zone.empty()) return true;
		if(zone[0] == '/') return files::readPart(zone, 0, 4) == "TZif";
		if(fixedOffset(zone)) return false;
		return wallClock::isZone(zone) || wallClock::isRule(zone);
	}

	// The zone an old name in TZ stands for where the system has no file for it, as the C library then shows UTC; '' for
	// any other TZ.
	std::string zoneOfOldTz() {
		const char* set = std::getenv("TZ");
		if(set == nullptr) return "";
		const std::string zone = text::trimLeft(set, ":");
		if(zone.empty() || zone[0] == '/') return "";
		const std::string name = filedName(zone);
		if(name == zone) return "";
		return name;
	}

	std::string zoneShown(const std::string& zone) {
		if(zone.empty()) return wallClock::localZone();
		return zone;
	}

	std::string dateLetter(char letter, const wallClock::moment& moment) {
		if(letter == 'd') return text::format("%02d", moment.day);
		if(letter == 'j') return std::to_string(moment.day);
		if(letter == 'D') return WEEKDAYS[static_cast<std::size_t>(moment.weekday)].substr(0, 3);
		if(letter == 'l') return WEEKDAYS[static_cast<std::size_t>(moment.weekday)];
		if(letter == 'N') return std::to_string((moment.weekday + 6) % 7 + 1);
		if(letter == 'w') return std::to_string(moment.weekday);
		if(letter == 'z') return std::to_string(moment.yearDay);
		if(letter == 'm') return text::format("%02d", moment.month);
		if(letter == 'n') return std::to_string(moment.month);
		if(letter == 'M') return MONTHS[static_cast<std::size_t>(moment.month - 1)].substr(0, 3);
		if(letter == 'F') return MONTHS[static_cast<std::size_t>(moment.month - 1)];
		if(letter == 'Y') return yearText(moment.year);
		if(letter == 'x') return isoYear(moment.year);
		if(letter == 'y') return text::format("%02lld", moment.year % 100);
		return "";
	}

	std::string timeLetter(char letter, const wallClock::moment& moment) {
		const bool isMorning = moment.hour < 12;
		if(letter == 'H') return text::format("%02d", moment.hour);
		if(letter == 'G') return std::to_string(moment.hour);
		if(letter == 'h') return text::format("%02d", hourOfTwelve(moment.hour));
		if(letter == 'g') return std::to_string(hourOfTwelve(moment.hour));
		if(letter == 'i') return text::format("%02d", moment.minute);
		if(letter == 's') return text::format("%02d", moment.second);
		if(letter == 'A' && isMorning) return "AM";
		if(letter == 'A') return "PM";
		if(letter == 'a' && isMorning) return "am";
		if(letter == 'a') return "pm";
		if(letter == 'T') return moment.abbreviation;
		if(letter == 'P') return wallClock::offsetZone(moment.offset);
		if(letter == 'O') return offsetText(moment.offset, "");
		return "";
	}
}

long long wallClock::now() {
	return static_cast<long long>(std::time(nullptr));
}

double wallClock::preciseNow() {
	return std::chrono::duration<double>(std::chrono::system_clock::now().time_since_epoch()).count();
}

void wallClock::sleep(double seconds) {
	std::this_thread::sleep_for(std::chrono::duration<double>(seconds));
}

long long wallClock::daysBefore(long long year, int month, int day) {
	const long long shiftedYear = year - (month <= 2);
	long long era = shiftedYear / 400;
	if(shiftedYear < 0) era = (shiftedYear - 399) / 400;
	const long long yearOfEra = shiftedYear - era * 400;
	const long long dayOfYear = (153 * ((month + 9) % 12) + 2) / 5 + day - 1;
	const long long dayOfEra = yearOfEra * 365 + yearOfEra / 4 - yearOfEra / 100 + dayOfYear;
	return era * 146097 + dayOfEra - 719468;
}

// Until it is destroyed no other thread has a date in another zone, or starts a program with this one in its TZ.
wallClock::keptZone::keptZone(const std::string& zone) {
	zonesHeld held(process::sharedState());
	std::string name = zone;
	if(name.empty()) name = chosenZone();
	if(name.empty()) {
		isTzAsked = true;
		name = zoneOfOldTz();
	}
	if(!name.empty() && !fixedOffset(name)) {
		const std::string wanted = ":" + filedName(name);
		const char* set = std::getenv("TZ");
		isChanged = set == nullptr || wanted != set;
		if(isChanged && set != nullptr) previous = set;
		if(isChanged) ::setenv("TZ", wanted.c_str(), 1);
	}
	::tzset();
	// The destructor gives it back.
	held.release();
}

wallClock::keptZone::~keptZone() {
	const zonesHeld held(process::sharedState(), std::adopt_lock);
	if(!isChanged) return;
	if(previous) {
		::setenv("TZ", previous->c_str(), 1);
	} else {
		::unsetenv("TZ");
	}
	::tzset();
}

wallClock::moment wallClock::at(long long epoch, const std::string& zone) {
	if(zone.empty()) {
		const std::string chosen = chosenZone();
		if(!chosen.empty()) return at(epoch, chosen);
	}
	if(zone == "UTC") return inUtc(epoch, 0);
	const std::optional<int> offset = fixedOffset(zone);
	if(offset) return inUtc(epoch, *offset);
	const keptZone kept(zone);
	const nearMoment near = broughtNear(epoch);
	const std::time_t time = static_cast<std::time_t>(near.epoch);
	std::tm broken = {};
	::localtime_r(&time, &broken);
	moment moment = fromTm(broken, near.yearsOff);
	moment.offset = static_cast<int>(broken.tm_gmtoff);
	moment.abbreviation = broken.tm_zone;
	return moment;
}

long long wallClock::epochOf(long long year, int month, int day, int hour, int minute, int second,
	const std::string& zone) {
	const int monthIndex = month - 1;
	const int carriedYears = (monthIndex - ((monthIndex % 12) + 12) % 12) / 12;
	const int plainMonth = monthIndex - carriedYears * 12 + 1;
	const long long wall = (daysBefore(year + carriedYears, plainMonth, 1) + day - 1) * DAY_SECONDS
		+ hour * 3600LL + minute * 60LL + second;
	const std::optional<int> fixed = fixedOffset(zone);
	if(fixed) return wall - *fixed;
	const int before = at(wall - DAY_SECONDS, zone).offset;
	if(at(wall - before, zone).offset == before) return wall - before;
	const int after = at(wall + DAY_SECONDS, zone).offset;
	if(at(wall - after, zone).offset == after) return wall - after;
	return wall - before;
}

std::string wallClock::format(std::string_view pattern, long long epoch, const std::string& zone) {
	const moment moment = at(epoch, zone);
	std::string formatted;
	for(std::size_t index = 0; index < pattern.size(); index++) {
		const char letter = pattern[index];
		if(letter == '\\' && index + 1 < pattern.size()) {
			index++;
			formatted += pattern[index];
			continue;
		}
		if(letter == 'c') {
			formatted += isoYear(moment.year) + text::format("-%02d-%02dT%02d:%02d:%02d", moment.month, moment.day,
				moment.hour, moment.minute, moment.second) + offsetZone(moment.offset);
		} else if(letter == 'U') {
			formatted += std::to_string(epoch);
		} else if(letter == 'e') {
			formatted += zoneShown(zone);
		} else {
			std::string shown = dateLetter(letter, moment);
			if(shown.empty()) shown = timeLetter(letter, moment);
			if(shown.empty()) shown = std::string(1, letter);
			formatted += shown;
		}
	}
	return formatted;
}

bool wallClock::isZone(const std::string& name) {
	return name == "UTC" || fixedOffset(name) || holdsZone(name) || oldNames().contains(name);
}

std::string wallClock::offsetZone(int seconds) {
	return offsetText(seconds, ":");
}

bool wallClock::isRule(const std::string& zone) {
	return regex::matches(ZONE_RULE, zone);
}

Strings wallClock::zoneNames() {
	std::set<std::string> names = {"UTC"};
	const Strings listed = text::split("\n", files::read(zoneFolder() + "/zone.tab").value_or(""));
	for(const std::string& line : listed) {
		const Strings columns = text::split("\t", line);
		if(columns.size() >= 3 && line[0] != '#') names.insert(columns[2]);
	}
	return Strings(names.begin(), names.end());
}

const Strings& wallClock::allZoneNames() {
	const zonesHeld held(process::sharedState());
	static const Strings all = []() {
		const Strings current = zoneNames();
		std::set<std::string> names(current.begin(), current.end());
		for(const auto& [name, zone] : oldNames()) names.insert(name);
		for(const std::string& name : filedNames()) names.insert(name);
		return Strings(names.begin(), names.end());
	}();
	return all;
}

std::string wallClock::localZone() {
	const std::string chosen = chosenZone();
	if(!chosen.empty()) return chosen;
	return machineZone();
}

std::string wallClock::unknownTz() {
	const zonesHeld held(process::sharedState());
	const char* set = std::getenv("TZ");
	if(!isTzAsked || set == nullptr || namesZone(set)) return "";
	return set;
}

std::string wallClock::machineZone(const std::string& localtime) {
	const zonesHeld held(process::sharedState());
	isTzAsked = true;
	if(!unknownTz().empty()) return "UTC";
	const char* set = std::getenv("TZ");
	std::string zone;
	if(set == nullptr) {
		zone = zoneOfLocaltime(localtime);
	} else {
		zone = text::trimLeft(set, ":");
	}
	// The C library reads an empty TZ as UTC, too.
	if(zone.empty()) return "UTC";
	if(zone[0] != '/' || set == nullptr) return zone;
	const std::string name = zoneOfFile(zone);
	if(name.empty()) return zone;
	return name;
}
