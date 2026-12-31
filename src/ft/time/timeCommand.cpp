#include "argParser.h"
#include "commands.h"
#include "dateText.h"
#include "fail.h"
#include "ftReport.h"
#include "regex.h"
#include "timeReading.h"
#include "wallClock.h"
#include "zoneLookup.h"

#include <algorithm>
#include <cstdlib>

namespace {
	struct spanUnit {
		const char* suffix;
		long long seconds;
	};

	constexpr spanUnit SPAN_UNITS[] = {{"d", 86400}, {"h", 3600}, {"m", 60}, {"s", 1}};
	// Units in a how-long-ago: enough to place a time at a glance.
	constexpr std::size_t BRIEF_UNITS = 2;
	const std::string ISO_TIME = "x-m-d\\TH:i:sP";
	constexpr long long SECOND_MICROSECONDS = 1000000;

	// The label each zone is shown under, by its name.
	using zoneLabels = orderedMap<std::string, std::string>;

	class timeCommand : public ftCommand {
	public:
		std::string name() const override;
		std::string summary() const override;
		std::string helpText() const override;
		Json spec() const override;
		int run(const Strings& arguments) override;
	};

	// UTC first, then the machine's zone when it is not UTC, then each zone asked for, or the user's own when none is,
	// once each. The zone to names comes before the others.
	zoneLabels shownZones(const zoneLabels& toZone, const Strings& asked) {
		zoneLabels zones = toZone;
		for(const std::string& name : asked) {
			const std::string zone = zoneLookup::named(name);
			if(!zones.has(zone)) zones[zone] = zone;
		}
		if(zones.empty()) {
			const std::string own = zoneLookup::shownZone();
			zones[own] = own;
		}
		zoneLabels labels = {{"UTC", "UTC"}};
		const std::string machine = zoneLookup::machineName();
		if(!zoneLookup::isUtc(machine)) labels[machine] = machine + " (local)";
		for(const auto& [zone, label] : zones) {
			if(!labels.has(zone) && !zoneLookup::isUtc(zone)) labels[zone] = label;
		}
		return labels;
	}

	// The zones asked for by their own names, once each, without those that are UTC.
	Strings zonesBesideUtc(const Strings& asked) {
		Strings zones;
		for(const std::string& name : asked) {
			const std::string zone = zoneLookup::named(name);
			if(!zoneLookup::isUtc(zone) && !text::isOneOf(zone, zones)) zones.push_back(zone);
		}
		return zones;
	}

	// ".8" for 800000 microseconds, '' for none.
	std::string fractionText(long long microseconds) {
		if(microseconds == 0) return "";
		return text::trimRight(text::format(".%06lld", microseconds), "0");
	}

	// 1d 3h 30m 15s: at most so many units, counted from the largest one present, zero units left out. A fraction, as
	// fractionText() gives it, is for a span shown in all its units.
	std::string spanWords(long long seconds, std::size_t mostUnits, const std::string& fraction = "") {
		Strings parts;
		std::size_t unitsLeft = mostUnits;
		for(const spanUnit& unit : SPAN_UNITS) {
			const long long amount = seconds / unit.seconds;
			seconds %= unit.seconds;
			if(unitsLeft == mostUnits && amount == 0) continue;
			if(unitsLeft == 0) break;
			unitsLeft--;
			std::string figures = std::to_string(amount);
			if(unit.seconds == 1) figures += fraction;
			if(figures != "0") parts.push_back(figures + unit.suffix);
		}
		if(parts.empty()) return "0" + fraction + "s";
		return text::join(" ", parts);
	}

	// "; that is 3h ago", or nothing for the moment that is now itself.
	std::string distanceWords(long long secondsFromNow) {
		if(secondsFromNow < 0) return "; that is " + spanWords(-secondsFromNow, BRIEF_UNITS) + " ago";
		if(secondsFromNow > 0) return "; that is in " + spanWords(secondsFromNow, BRIEF_UNITS);
		return "";
	}

	// UTC-5, UTC+0, UTC+5:30.
	std::string offsetName(int seconds) {
		std::string sign = "+";
		if(seconds < 0) sign = "-";
		const int minutes = std::abs(seconds) / 60;
		const std::string name = "UTC" + sign + std::to_string(minutes / 60);
		if(minutes % 60 == 0) return name;
		return name + text::format(":%02d", minutes % 60);
	}

	// 2026-12-08 10:42:05 EST (UTC-5) Tuesday. A zone with no abbreviation of its own prints its offset as one
	// (+04), which the (UTC+4) already says, so it is left out. A fraction follows the seconds.
	std::string clockReading(long long time, const std::string& zone, const std::string& fraction = "") {
		const wallClock::moment moment = wallClock::at(time, zone);
		std::string abbreviation = moment.abbreviation + " ";
		if(abbreviation[0] == '+' || abbreviation[0] == '-') abbreviation = "";
		return wallClock::format("Y-m-d H:i:s", time, zone) + fraction + " " + abbreviation + "("
			+ offsetName(moment.offset) + ") " + wallClock::format("l", time, zone);
	}

	// The days from 1970 to the date a zone has then.
	long long dayNumber(long long time, const std::string& zone) {
		const wallClock::moment moment = wallClock::at(time, zone);
		return wallClock::daysBefore(moment.year, moment.month, moment.day);
	}

	std::string dateSplitLine(long long time, const zoneLabels& labels) {
		const std::string utcDate = wallClock::format("Y-m-d", time, "UTC");
		const long long utcDay = dayNumber(time, "UTC");
		Strings others;
		for(const auto& [name, label] : labels) {
			const std::string date = wallClock::format("Y-m-d", time, name);
			const long long day = dayNumber(time, name);
			if(day < utcDay) others.push_back("still " + date + " in " + name);
			if(day > utcDay) others.push_back("already " + date + " in " + name);
		}
		if(others.empty()) return "";
		return "It is " + utcDate + " in UTC but " + text::join(", ", others) + ".\n";
	}

	void printReadingNotes(const timeReading::reading& reading) {
		for(const std::string& note : reading.notes) ftReport::note(note);
	}

	// One line per zone; a pipe step reads zone TAB the ISO 8601 time there.
	void printMoment(const timeReading::reading& reading, const zoneLabels& labels, long long now) {
		const long long time = reading.epoch;
		ftReport::verdict(wallClock::format("x-m-d\\TH:i:s\\Z", time, "UTC")
			+ ", epoch " + std::to_string(time) + distanceWords(time - now));
		printReadingNotes(reading);
		std::size_t width = 0;
		for(const auto& [name, label] : labels) width = std::max(width, label.size());
		for(const auto& [name, label] : labels) {
			ftReport::row(text::padRight(label, width) + "  " + clockReading(time, name) + "\n",
				name + "\t" + wallClock::format(ISO_TIME, time, name) + "\n");
		}
		ftReport::label(dateSplitLine(time, labels));
	}

	// "; to named no zone and was read as UTC: ..." for each side of a span read in an assumed zone, when that may
	// not be where it was written: the other side names its own zone, or zones= asks for one the assumed zone is not.
	// A note under the span is read past, so this goes on its verdict. Not for a caller that named the zone with
	// in_zone.
	std::string assumedZoneWords(const timeReading::reading& from, const timeReading::reading& to,
			const Strings& askedZones) {
		std::string words;
		if(!from.assumed.empty()) words += "; at named no zone and was read as " + from.assumed;
		if(!to.assumed.empty()) words += "; to named no zone and was read as " + to.assumed;
		if(words.empty()) return "";
		const std::string assumed = std::max(from.assumed, to.assumed);
		const bool isMixed = from.assumed != to.assumed;
		const bool asksAnother = std::any_of(askedZones.begin(), askedZones.end(),
			[&](const std::string& zone) { return zoneLookup::canonicalName(zone) != assumed; });
		if(!isMixed && !asksAnother) return "";
		return words + ": zones= only picks the zones shown; to read a time in another zone, write the zone into it"
			" ('2026-03-08 04:17:00 America/New_York')";
	}

	bool isEarlier(const timeReading::reading& one, const timeReading::reading& other) {
		if(one.epoch != other.epoch) return one.epoch < other.epoch;
		return one.microseconds < other.microseconds;
	}

	// The two times, in UTC and in each of the zones, and the span between them; a pipe step reads the span's seconds.
	void printSpan(const timeReading::reading& from, const timeReading::reading& to, const Strings& zones,
			const std::string& zoneWords) {
		const timeReading::reading* first = &from;
		const timeReading::reading* last = &to;
		std::string direction = "after";
		std::string sign;
		if(isEarlier(to, from)) {
			std::swap(first, last);
			direction = "before";
			sign = "-";
		}
		long long seconds = last->epoch - first->epoch;
		long long microseconds = last->microseconds - first->microseconds;
		if(microseconds < 0) {
			seconds--;
			microseconds += SECOND_MICROSECONDS;
		}
		const std::string fraction = fractionText(microseconds);
		const std::string signedSeconds = sign + std::to_string(seconds) + fraction;
		ftReport::verdict("to is " + spanWords(seconds, std::size(SPAN_UNITS), fraction) + " " + direction + " at ("
			+ signedSeconds + " seconds)" + zoneWords);
		printReadingNotes(from);
		printReadingNotes(to);
		// Two ends of one fraction are whole seconds apart, which their clocks show without it.
		std::string fromFraction;
		std::string toFraction;
		if(!fraction.empty()) {
			fromFraction = fractionText(from.microseconds);
			toFraction = fractionText(to.microseconds);
		}
		ftReport::label("at  " + clockReading(from.epoch, "UTC", fromFraction) + "\nto  "
			+ clockReading(to.epoch, "UTC", toFraction) + "\n");
		std::size_t width = 0;
		for(const std::string& zone : zones) width = std::max(width, zone.size());
		for(const std::string& zone : zones) {
			const std::string label = text::padRight(zone, width) + "  ";
			ftReport::label("at  " + label + clockReading(from.epoch, zone, fromFraction) + "\nto  " + label
				+ clockReading(to.epoch, zone, toFraction) + "\n");
		}
		ftReport::row("", signedSeconds + "\n");
	}

	// The zone a to names when it is one and no time, none for anything else: to="America/Chicago" asks for at there,
	// and so does to="PST", which is shown under that label.
	zoneLabels zoneIn(const std::string& to) {
		std::string named;
		if(regex::matches("~^[A-Za-z][\\w/+-]*$~", to)) named = zoneLookup::canonicalName(to);
		if(!named.empty()) return {{named, named}};
		const std::optional<std::string> zone = dateText::zoneAlone(to);
		if(!zone) return {};
		if(!wallClock::isZone(*zone)) zoneLookup::refuse(to);
		return {{*zone, to}};
	}
}

commands::Made commands::time() {
	return std::make_unique<timeCommand>();
}

std::string timeCommand::name() const {
	return "time";
}

std::string timeCommand::summary() const {
	return "show a time in several zones, how long ago it was, or the span between two";
}

std::string timeCommand::helpText() const {
	return "usage: ft time [--at <time>] [--to <time>] [--in-zone <zone>] [zone...]\n\n"
		"Prints now, or --at, in UTC, the machine's zone and each zone named (by default FT_ZONE,\n"
		"else \"zone\" in the settings file), with the epoch seconds, ISO 8601 and the weekday, how long ago\n"
		"it is, and whether the zones are on different dates. With --to, prints the span from\n"
		"--at (default now) to it, with both ends in UTC and each zone named; a --to that is a zone asks\n"
		"for --at in that zone.\n\n"
		+ argParser::optionsHelp(spec());
}

Json timeCommand::spec() const {
	return Json::object({
		{"tool", "time"},
		{"base", false},
		{"input", nullptr},
		{"data", "zone, ISO time; with to: seconds"},
		{"examples", Json::list({Json::object({{"args", Json::list({"--at", "2026-01-01 00:00 UTC", "Asia/Tokyo"})},
			{"expect", "result"}})})},
		{"description", "Dates without arithmetic (date -u, date -d @N): now or at (epoch s or ms, ISO, \"tomorrow 9am\") "
			"in UTC, the machine zone and zones, with epoch, weekday and age; to= gives the span from at to it."},
		{"params", Json::object({
			{"at", Json::object({{"type", "string"}, {"cli", "--at"}, {"placeholder", "time"},
				{"description", "Epoch s or ms, ISO, or a phrase (default now)"}})},
			{"to", Json::object({{"type", "string"}, {"cli", "--to"}, {"placeholder", "time"},
				{"description", "The span's end, from at; or a zone"}})},
			{"in_zone", Json::object({{"type", "string"}, {"cli", "--in-zone"}, {"placeholder", "zone"},
				{"description", "Zone for a time that names none (default UTC)"}})},
			{"zones", Json::object({{"type", "array"}, {"cli", "positional"},
				{"description", "Zones to show (default: the settings' zone)"}})},
		})},
		{"records", true},
	});
}

int timeCommand::run(const Strings& arguments) {
	const auto [flags, zones] = argParser::parseSpec(spec(), arguments);
	const std::string assumedZone = zoneLookup::named(flags.text("--in-zone", "UTC"));
	const long long now = wallClock::now();
	timeReading::reading at = {now, 0, {}, ""};
	if(flags.has("--at")) at = timeReading::of(flags.text("--at"), assumedZone, now);
	const zoneLabels toZone = zoneIn(flags.text("--to"));
	if(toZone.empty() && flags.has("--to")) {
		const timeReading::reading to = timeReading::of(flags.text("--to"), assumedZone, now);
		std::string zoneWords;
		if(!flags.has("--in-zone")) zoneWords = assumedZoneWords(at, to, zones);
		printSpan(at, to, zonesBesideUtc(zones), zoneWords);
		return FT_OK;
	}
	printMoment(at, shownZones(toZone, zones), now);
	return FT_OK;
}
