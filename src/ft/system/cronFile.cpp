#include "cronFile.h"

#include "crontabText.h"
#include "process.h"
#include "regex.h"
#include "wallClock.h"
#include "zoneLookup.h"

#include <algorithm>
#include <pwd.h>

namespace {
	const std::string ZONE_LINE = "~^(CRON_TZ|TZ)\\s*=\\s*[\"']?([^\"']*)~";
	const std::string VARIABLE_LINE = "~^[A-Za-z_]\\w*\\s*=~";
	const std::string USER_NAME = "~^[a-z_][a-z0-9_-]{0,31}\\$?$~i";
	const std::string SPACES = "~\\s+~";

	bool isBlankOrComment(const std::string& line) {
		return line.empty() || line[0] == '#';
	}

	std::size_t timingFieldsOf(const std::string& line) {
		if(line[0] == '@') return 1;
		return 5;
	}

	Strings firstFields(const std::string& line, std::size_t count) {
		return regex::split(SPACES, line, static_cast<long long>(count));
	}

	cronEntry entryOf(const std::string& line, const std::string& owner, const std::string& zone) {
		const std::size_t timingFields = timingFieldsOf(line);
		std::size_t leadingFields = timingFields;
		std::string userWords;
		if(owner.empty()) {
			leadingFields++;
			userWords = ", a user";
		}
		const Strings parts = firstFields(line, leadingFields + 1);
		const std::size_t written = std::min(timingFields, parts.size());
		const std::string timing = text::join(" ",
			Strings(parts.begin(), parts.begin() + static_cast<std::ptrdiff_t>(written)));
		cronEntry entry = {.timing = timing, .user = owner, .command = "", .zone = zone,
			.schedule = cronSchedule(timing), .problem = "",
			.source = "", .line = 0, .next = std::nullopt};
		if(parts.size() <= leadingFields) {
			entry.problem = "too few fields for a schedule" + userWords + " and a command";
			return entry;
		}
		if(owner.empty()) entry.user = parts[timingFields];
		entry.command = parts.back();
		entry.problem = entry.schedule.problem();
		return entry;
	}

	// The field after each entry's schedule, '' for an entry with no command after it.
	Strings userFields(const Strings& lines) {
		Strings users;
		for(const std::string& line : lines) {
			const std::string entry = text::trim(line);
			if(isBlankOrComment(entry) || regex::matches(VARIABLE_LINE, entry)) continue;
			const std::size_t timingFields = timingFieldsOf(entry);
			const Strings parts = firstFields(entry, timingFields + 2);
			if(parts.size() == timingFields + 2) {
				users.push_back(parts[timingFields]);
			} else {
				users.push_back("");
			}
		}
		return users;
	}

	// '' for what is no zone.
	std::string zoneNamed(const std::string& written) {
		if(wallClock::isRule(written)) return written;
		return zoneLookup::canonicalName(written);
	}

	bool isAccount(const std::string& name) {
		return !name.empty() && ::getpwnam(name.c_str()) != nullptr;
	}

	bool couldBeAccount(const std::string& name) {
		return regex::matches(USER_NAME, name) && process::find(name).empty();
	}
}

CronEntries cronFile::entriesOf(const crontab& given, std::string zone, long long now) {
	CronEntries entries;
	std::optional<std::string> cronZone;
	std::size_t number = 0;
	for(const std::string& line : given.lines) {
		number++;
		const std::string written = text::trim(line);
		if(isBlankOrComment(written)) continue;
		const std::optional<regex::match> zoneLine = regex::first(ZONE_LINE, written);
		if(zoneLine) {
			const std::string named = zoneNamed(text::trim((*zoneLine)[2]));
			if((*zoneLine)[1] == "CRON_TZ") {
				cronZone = named;
			} else {
				zone = named;
			}
			continue;
		}
		if(regex::matches(VARIABLE_LINE, written)) continue;
		cronEntry entry = entryOf(written, given.owner, cronZone.value_or(zone));
		entry.source = given.source;
		entry.line = number;
		std::string clock = entry.zone;
		if(clock.empty()) clock = "UTC";
		if(entry.problem.empty()) entry.next = entry.schedule.runAfter(now, clock);
		entries.push_back(std::move(entry));
	}
	return entries;
}

bool cronFile::hasUserField(const crontab& given) {
	const Strings users = userFields(given.lines);
	if(users.empty()) return false;
	if(std::all_of(users.begin(), users.end(), isAccount)) return true;
	if(!std::all_of(users.begin(), users.end(), couldBeAccount)) return false;
	if(crontabText::isSystemPlace(given.source)) return true;
	return users.size() > 1
		&& std::all_of(users.begin(), users.end(), [&](const std::string& user) { return user == users[0]; });
}
