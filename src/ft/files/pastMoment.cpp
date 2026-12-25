#include "pastMoment.h"

#include "dateText.h"
#include "fail.h"
#include "files.h"
#include "regex.h"
#include "wallClock.h"
#include "wording.h"

namespace {
	const std::string AGE = "~^(\\d+)([smhdw])$~";

	long long secondsIn(char unit) {
		if(unit == 'm') return 60;
		if(unit == 'h') return 3600;
		if(unit == 'd') return 86400;
		if(unit == 'w') return 604800;
		return 1;
	}
}

long long pastMoment::from(const std::string& when, const std::string& flag) {
	if(files::exists(when)) return files::modified(when);
	if(const auto age = regex::first(AGE, when)) {
		const long long count = text::toInteger((*age)[1]);
		const long long unit = secondsIn((*age)[2][0]);
		if(count > dateText::FURTHEST_SECONDS / unit) {
			fail(flag + " " + when + " goes back more than 3 billion years; it takes a date, an age like 2h or 3d, or a file");
		}
		return wallClock::now() - count * unit;
	}
	const std::optional<long long> time = dateText::epochOf(when);
	if(!time) fail(flag + " takes a date, an age like 2h or 3d, or a file, not " + when);
	return *time;
}

std::string pastMoment::shown(long long time) {
	return wallClock::format("Y-m-d H:i:s", time) + " (" + duration::ago(time) + ")";
}
