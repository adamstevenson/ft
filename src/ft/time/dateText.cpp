#include "dateText.h"

#include "orderedMap.h"
#include "regex.h"
#include "wallClock.h"
#include "zoneLookup.h"

#include <algorithm>
#include <charconv>
#include <cstdlib>

namespace {
	constexpr long long DAY_SECONDS = 86400;
	constexpr long long SECOND_MICROSECONDS = 1000000;
	// A date without a year is checked against one that is no leap year.
	constexpr long long ANY_YEAR = 1;
	using dateText::FURTHEST_SECONDS;
	// With this bound too, the seconds of all a text adds up fit a long long.
	constexpr long long FURTHEST_YEARS = 3000000000;
	const std::string DAY_NAMES = "sunmontuewedthufrisat";
	const std::string MONTH_NAMES = "janfebmaraprmayjunjulaugsepoctnovdec";
	const Strings ROMAN_MONTHS = {"i", "ii", "iii", "iv", "v", "vi", "vii", "viii", "ix", "x", "xi", "xii"};
	const Strings ORDINALS = {"first", "second", "third", "fourth", "fifth", "sixth", "seventh", "eighth", "ninth",
		"tenth", "eleventh", "twelfth"};
	// Seconds east of UTC of each abbreviation, daylight time included.
	const std::string ABBREVIATIONS = " acdt 37800 acst 34200 addt -7200 adt -10800 aedt 39600 aest 36000 ahdt -32400"
		" ahst -36000 akdt -28800 akst -32400 amt -13840 apt -10800 ast -14400 awdt 32400 awst 28800 awt -10800"
		" bdst 7200 bdt -36000 bmt -14309 bst 3600 cast 34200 cat 7200 cddt -14400 cdt -18000 cemt 10800 cest 7200"
		" cet 3600 cmt -15408 cpt -18000 cst -21600 cwt -18000 chst 36000 dmt -1521 eat 10800 eddt -10800 edt -14400"
		" eest 10800 eet 7200 emt -26248 ept -14400 est -18000 ewt -14400 ffmt -14660 fmt -4056 gdt 39600 gmt 0"
		" gst 36000 hdt -32400 hkst 32400 hkt 28800 hmt -19776 hpt -34200 hst -36000 hwt -34200 iddt 14400 idt 10800"
		" imt 25025 ist 7200 jdt 36000 jmt 8440 jst 32400 kdt 36000 kmt 5736 kst 32400 lst 9394 mddt -18000"
		" mdst 16279 mdt -21600 mest 7200 met 3600 mmt 9017 mpt -21600 msd 14400 msk 10800 mst -25200 mwt -21600"
		" nddt -5400 ndt -9000 npt -9000 nst -12600 nwt -9000 nzdt 46800 nzmt 41400 nzst 43200 pddt -21600 pdt -25200"
		" pkst 21600 pkt 18000 plmt 25590 pmt -13236 ppmt -17340 ppt -25200 pst -28800 pwt -25200 qmt -18840 rmt 5794"
		" sast 7200 sdmt -16800 sjmt -20173 smt -13884 sst -39600 tbmt 10751 tmt 12344 uct 0 utc 0 wast 7200 wat 3600"
		" wemt 7200 west 3600 wet 0 wib 25200 wita 28800 wit 32400 wmt 5040 yddt -25200 ydt -28800 ypt -28800"
		" yst -32400 ywt -28800 a 3600 b 7200 c 10800 d 14400 e 18000 f 21600 g 25200 h 28800 i 32400 k 36000 l 39600"
		" m 43200 n -3600 o -7200 p -10800 q -14400 r -18000 s -21600 t -25200 u -28800 v -32400 w -36000 x -39600"
		" y -43200 z 0 ";
	constexpr std::size_t LONGEST_ABBREVIATION = 5;
	// Those that several zones go by, first with the one of ABBREVIATIONS.
	const std::vector<dateText::sharedZone> SHARED_ZONES = {
		{"IST", {7200, "Israel"}, {{19800, "India"}, {3600, "Ireland"}}},
		{"CST", {-21600, "US Central"}, {{28800, "China"}, {-18000, "Cuba"}}},
		{"BST", {3600, "British Summer Time"}, {{21600, "Bangladesh"}}},
		{"AST", {-14400, "Atlantic"}, {{10800, "Arabia"}}}};
	const Strings WEEKDAYS = {"Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"};
	const std::string YEAR_ALONE = "~^(?:19|20)[0-9]{2}$~";
	// The NUL bytes put after a text, which some forms end with.
	constexpr std::size_t PADDING = 2;

	enum class monthEdge { none, first, last };
	enum class countedDays { none, workdays, weekdayOfMonth, lastWeekdayOfMonth };
	// How a weekday is counted: from tomorrow, from today, or within the week a text such as "next week" names.
	enum class weekdayCount { fromTomorrow = 0, fromToday = 1, withinWeek = 2 };

	// "2 days ago", "last monday", "first day of next month": what a text adds to a date.
	struct dateShift {
		long long years = 0;
		long long months = 0;
		long long days = 0;
		long long seconds = 0;
		long long microseconds = 0;
		std::optional<long long> weekday;
		// The weeks that "next monday" or "2 mondays" counts, in days and apart from other days, as they alone decide
		// whether today is such a monday.
		long long weekdayDays = 0;
		weekdayCount counting = weekdayCount::fromTomorrow;
		countedDays counted = countedDays::none;
		long long workdays = 0;
		monthEdge edge = monthEdge::none;
	};

	struct namedZone {
		// From an offset or an abbreviation; without it the zone is the one named.
		std::optional<int> offset;
		std::string name;
	};

	// What a text says, less what it leaves out.
	struct writtenDate {
		std::optional<long long> year;
		std::optional<long long> month;
		std::optional<long long> day;
		std::optional<long long> hour;
		long long minute = 0;
		long long second = 0;
		std::optional<long long> microsecond;
		bool hasDate = false;
		// The day of the month is written, not only the month.
		bool hasDay = false;
		// A weekday by its name alone, which beside a whole date says which day that is.
		std::optional<long long> bareWeekday;
		// An ordinal, an amount or a week is written, so that a weekday may be another than the date's.
		bool isCounted = false;
		// Four digits after a time are a year, so times are counted.
		int times = 0;
		std::optional<namedZone> zone;
		dateShift shift;
	};

	bool isWithin(long long value, long long bound) {
		return value >= -bound && value <= bound;
	}

	bool isWithinReach(const writtenDate& date) {
		const dateShift& shift = date.shift;
		return isWithin(date.year.value_or(0), FURTHEST_YEARS) && isWithin(shift.years, FURTHEST_YEARS)
			&& isWithin(shift.months, FURTHEST_YEARS * 12) && isWithin(shift.days, FURTHEST_YEARS * 366)
			&& isWithin(shift.weekdayDays, FURTHEST_YEARS * 366)
			&& isWithin(shift.workdays, FURTHEST_YEARS * 366) && isWithin(shift.seconds, FURTHEST_SECONDS)
			&& isWithin(shift.microseconds, FURTHEST_SECONDS);
	}

	long long quotientBelow(long long value, long long divisor) {
		long long quotient = value / divisor;
		if(value % divisor < 0) quotient--;
		return quotient;
	}

	long long weekdayOf(long long year, long long month, long long day) {
		const long long days = wallClock::daysBefore(year, static_cast<int>(month), 1) + day - 1;
		return ((days + 4) % 7 + 7) % 7;
	}

	// The three-letter name in a run of them, by its number from 0.
	std::optional<long long> placeAmong(const std::string& names, const std::string& name) {
		const std::size_t at = names.find(name.substr(0, 3));
		if(name.size() < 3 || at == text::npos || at % 3 != 0) return std::nullopt;
		return static_cast<long long>(at / 3);
	}

	std::optional<long long> weekdayNumber(const std::string& unit) {
		if(text::startsWith(unit, "month")) return std::nullopt;
		return placeAmong(DAY_NAMES, unit);
	}

	long long daysInMonth(long long year, long long month) {
		const int number = static_cast<int>(month);
		return wallClock::daysBefore(year + number / 12, number % 12 + 1, 1) - wallClock::daysBefore(year, number, 1);
	}

	long long monthNumber(const std::string& name) {
		const auto roman = std::find(ROMAN_MONTHS.begin(), ROMAN_MONTHS.end(), name);
		if(roman != ROMAN_MONTHS.end()) return roman - ROMAN_MONTHS.begin() + 1;
		return placeAmong(MONTH_NAMES, name).value_or(0) + 1;
	}

	// 1 for first and next, -1 for last and previous, 0 for this.
	long long ordinalNumber(const std::string& word) {
		if(word == "next") return 1;
		if(word == "last" || word == "previous") return -1;
		if(word == "eight") return 8;
		const auto found = std::find(ORDINALS.begin(), ORDINALS.end(), word);
		if(found == ORDINALS.end()) return 0;
		return found - ORDINALS.begin() + 1;
	}

	// The microseconds of ".25"; what is finer is dropped.
	long long fractionMicroseconds(const std::string& written) {
		return text::toInteger((written.substr(1) + "000000").substr(0, 6));
	}

	// The seconds of 5, 530, 0530, 05:30, 053015 and 05:30:15.
	int clockSeconds(const std::string& written) {
		Strings parts = text::split(":", written);
		if(parts.size() == 1) {
			std::string digits = written;
			if(digits.size() % 2 == 1) digits.insert(0, "0");
			parts.clear();
			for(std::size_t at = 0; at < digits.size(); at += 2) parts.push_back(digits.substr(at, 2));
		}
		parts.resize(3);
		return static_cast<int>(text::toInteger(parts[0]) * 3600 + text::toInteger(parts[1]) * 60
			+ text::toInteger(parts[2]));
	}

	std::optional<namedZone> readZone(const std::string& written) {
		std::string name = text::trim(written, " \t()");
		const std::string start = text::lower(name.substr(0, 4));
		if(start == "gmt+" || start == "gmt-" || start == "utc+" || start == "utc-") name.erase(0, 3);
		if(name.empty()) return std::nullopt;
		if(name[0] == '+') return namedZone{clockSeconds(name.substr(1)), ""};
		if(name[0] == '-') return namedZone{-clockSeconds(name.substr(1)), ""};
		if(name.size() <= LONGEST_ABBREVIATION) {
			const std::string entry = " " + text::lower(name) + " ";
			const std::size_t at = ABBREVIATIONS.find(entry);
			if(at != text::npos) return namedZone{std::atoi(ABBREVIATIONS.c_str() + at + entry.size()), ""};
		}
		const std::string canonical = zoneLookup::canonicalName(name);
		if(canonical.empty()) return std::nullopt;
		return namedZone{std::nullopt, canonical};
	}

	// The entry of SHARED_ZONES for a zone as written, nothing for one that is no such abbreviation.
	std::optional<dateText::sharedZone> sharedZoneOf(const std::string& written) {
		const std::string name = text::lower(text::trim(written, " \t()"));
		for(const dateText::sharedZone& zone : SHARED_ZONES) {
			if(name == text::lower(zone.name)) return zone;
		}
		return std::nullopt;
	}

	// "(UTC)" after "+0000", as mail programs write it: the name of an offset that is already there.
	bool isNameOfOffset(const std::string& written, const namedZone& zone) {
		if(!zone.offset || !text::startsWith(written, "(") || written.back() != ')') return false;
		const std::optional<namedZone> named = readZone(written);
		if(named && named->offset == zone.offset) return true;
		const std::optional<dateText::sharedZone> shared = sharedZoneOf(written);
		return shared && std::any_of(shared->others.begin(), shared->others.end(),
			[&zone](const dateText::sharedZone::meaning& other) { return other.offset == *zone.offset; });
	}

	// Reads a text a phrase at a time: at each place the form that takes the most of it, the first of equals.
	class phraseReader {
	public:
		explicit phraseReader(std::string_view given);

		writtenDate date;
		dateText::check check;
		bool isZoneAlone = false;

	private:
		struct form {
			std::string pattern;
			void (phraseReader::*read)(const regex::match& found);
			// It fits any word, and is taken only for one the tz database has.
			bool isZoneName = false;
		};

		// The text and its padding.
		std::string subject;
		// Set by a form that cannot stand where it does, such as a second date.
		bool isRefused = false;

		static const std::vector<form>& forms();
		static long long numberOf(const regex::match& found, const std::string& group);

		void readAll(std::size_t size);
		bool isWithinNumber(std::size_t at) const;
		void takeDate(const regex::match& found);
		void takeTime(const regex::match& found);
		void takeZone(const std::string& written);
		void clearTime();
		void startDay();
		bool contradictsTwelve() const;
		void add(long long amount, const std::string& unit, weekdayCount counting);
		void judge();
		void judgeWeekday();

		void readWritten(const regex::match& found);
		void readMonth(const regex::match& found);
		void readYear(const regex::match& found);
		void readFourDigits(const regex::match& found);
		void readWeek(const regex::match& found);
		void readEpoch(const regex::match& found);
		void readZonePhrase(const regex::match& found);
		void readNow(const regex::match& found);
		void readDayWord(const regex::match& found);
		void readNoon(const regex::match& found);
		void readMidnight(const regex::match& found);
		void readQuarter(const regex::match& found);
		void readMonthEdge(const regex::match& found);
		void readWeekdayOfMonth(const regex::match& found);
		void readWeekday(const regex::match& found);
		void readWeekPhrase(const regex::match& found);
		void readOrdinal(const regex::match& found);
		void readAmount(const regex::match& found);
		void readAgo(const regex::match& found);
	};

	phraseReader::phraseReader(std::string_view given) {
		const std::string trimmed = text::trim(given, " \t\n\r\v\f");
		if(trimmed.empty()) {
			check.stoppedAt = 0;
			return;
		}
		subject = trimmed + std::string(PADDING, '\0');
		readAll(trimmed.size());
		if(check.stoppedAt) return;
		if(regex::matches(YEAR_ALONE, trimmed)) {
			const std::string firstDay = trimmed + "-01-01";
			const std::string time = trimmed.substr(0, 2) + ":" + trimmed.substr(2);
			std::string problem = "it is a year alone; write " + firstDay;
			if(date.times > 0) problem = "it may be a year or " + time + "; write " + firstDay + " or " + time;
			check.warnings.push_back(problem);
			return;
		}
		if(date.hasDate && !date.hour) date.hour = 0;
		judge();
	}

	// The groups are y m d for a date in figures, n for a month's name, h i s f a for a time and its meridian, z for a
	// zone, r for an ordinal, u for a unit and c for a count.
	const std::vector<phraseReader::form>& phraseReader::forms() {
		static const std::string SPACE = "(?:[ \\t]+|(?:\\xC2\\xA0)+|(?:\\xE2\\x80\\xAF)+)";
		static const std::string HOUR = "(?<h>2[0-4]|[01]?[0-9])";
		static const std::string HOUR_PAIR = "(?<h>2[0-4]|[01][0-9])";
		static const std::string HALF_DAY_HOUR = "(?<h>1[0-2]|0?[1-9])";
		static const std::string MINUTE = "(?<i>[0-5]?[0-9])";
		static const std::string MINUTE_PAIR = "(?<i>[0-5][0-9])";
		static const std::string SECOND = "(?<s>60|[0-5]?[0-9])";
		static const std::string SECOND_PAIR = "(?<s>60|[0-5][0-9])";
		static const std::string MERIDIAN = "(?<a>[AaPp])\\.?[Mm]\\.?[\\x00\\t ]";
		static const std::string DAY_WORD = "(?:sun|mon|tues|wednes|thurs|fri|satur)days?|sun|mon|tue|wed|thu|fri|sat";
		static const std::string PLAIN_UNIT = "msecs?|milliseconds?|ms|\xC2\xB5secs?|\xC2\xB5s|"
			"microseconds?|usecs?|seconds?|secs?|minutes?|mins?"
			"|hours?|days?|fortnights?|forthnights?|months?|years?|weekdays?|weeks";
		static const std::string UNIT = PLAIN_UNIT + "|" + DAY_WORD;
		static const std::string SHORT_AMOUNT = "(?<c>[+-][0-9]+)(?<u>[smhdw])(?![A-Za-z0-9])";
		// The figures of "UTC+1 day" and "+2h" belong to an amount.
		static const std::string OFFSET = "(?:(?i:GMT|UTC)(?![+-][0-9]+" + SPACE + "?(?i:" + PLAIN_UNIT + "|week)))?"
			"(?![+-][0-9]+[smhdw](?![A-Za-z0-9]))[+-](?:(?:2[0-4]|[01][0-9])(?::[0-5][0-9]:(?:60|[0-5][0-9])"
			"|[0-5][0-9](?:60|[0-5][0-9]))"
			"|(?:2[0-4]|[01]?[0-9])(?::?[0-5]?[0-9])?)";
		static const std::string ZONE = "(?:" + OFFSET + "|[A-Z][a-z]+(?:[_/-][A-Za-z]+)+|\\(?[A-Za-z]{1,6}\\)?)";
		static const std::string YEAR = "(?<y>[0-9]{1,4})";
		static const std::string WHOLE_YEAR = "(?<y>[0-9]{4})";
		static const std::string MONTH = "(?<m>1[0-2]|0?[0-9])";
		static const std::string MONTH_PAIR = "(?<m>1[0-2]|0[0-9])";
		static const std::string DAY = "(?<d>3[01]|[0-2]?[0-9])(?:st|nd|rd|th)?";
		static const std::string DAY_PAIR = "(?<d>3[01]|[0-2][0-9])";
		static const std::string SHORT_MONTH = "(?<n>(?i:jan|feb|mar|apr|may|jun|jul|aug|sept?|oct|nov|dec))";
		static const std::string MONTH_WORD = "(?i:january|february|march|april|june|"
			"july|august|september|october|november|december"
			"|jan|feb|mar|apr|may|jun|jul|aug|sept?|oct|nov|dec)";
		static const std::string MONTH_NAME = "(?<n>" + MONTH_WORD + "|VIII|VII|VI|XII|XI|IV|IX|III|II|I|V|X)";
		static const std::string DATE_NO_YEAR = MONTH_NAME + "[ .\\t-]*" + DAY + "(?:[,.stndrh\\t ]+|\\x00)";
		static const std::string ORDINAL = "(?<r>(?i:first|second|third|fourth|fifth|sixth|seventh|"
			"eighth|eight|ninth|tenth|eleventh"
			"|twelfth|next|last|previous|this))";
		// "US/Eastern", "EST5EDT", "Etc/GMT+3". The figures of "Etc/GMT+3 days" belong to the days.
		static const std::string ZONE_NAME = "(?>[a-z][a-z0-9_]*(?:[/+-][a-z0-9_]+)*)"
			"(?!(?<=[0-9])" + SPACE + "(?:" + UNIT + "|week))";
		static const std::string DAY_LONG = WHOLE_YEAR + MONTH_PAIR + DAY_PAIR;
		static const std::string DASHED_DAY = WHOLE_YEAR + "-" + MONTH_PAIR + "-" + DAY_PAIR;
		static const std::string DATE_AND_HOUR = DATE_NO_YEAR + "[Tt]?" + HOUR + "[:.]";
		// A form is tried at one place only. PCRE would first look through the rest of the text for the characters it
		// must hold, which takes a long text the square of its length.
		static const auto anchored = [](const std::string& body) { return "~(*NO_START_OPT)\\G(?:" + body + ")~"; };
		static const auto anyCase = [](const std::string& body) { return anchored(body) + "i"; };
		static const std::vector<form> forms = {
			{anyCase("now"), &phraseReader::readNow},
			{anyCase("noon"), &phraseReader::readNoon},
			{anyCase("midnight"), &phraseReader::readMidnight},
			{anyCase("yesterday|today|tomorrow"), &phraseReader::readDayWord},
			{anchored("@(?<c>-?[0-9]+)(?<f>\\.[0-9]{0,6})?"), &phraseReader::readEpoch},
			{anyCase("(?<r>first|last) day of"), &phraseReader::readMonthEdge},
			{anchored("(?<r>(?i:back|front)) (?i:of) " + HOUR + "(?:" + SPACE + "?" + MERIDIAN + ")?"),
				&phraseReader::readQuarter},
			{anyCase(ORDINAL + SPACE + "(?<u>" + DAY_WORD + ")" + SPACE + "of"), &phraseReader::readWeekdayOfMonth},
			{anchored(HALF_DAY_HOUR + "(?:[:.]" + MINUTE_PAIR + ")?" + SPACE + "?" + MERIDIAN), &phraseReader::readWritten},
			{anchored(HALF_DAY_HOUR + "[:.]" + MINUTE + "[:.]" + SECOND_PAIR + SPACE + "?" + MERIDIAN),
				&phraseReader::readWritten},
			{anchored(HALF_DAY_HOUR + ":" + MINUTE_PAIR + ":" + SECOND_PAIR + "(?<f>[:.][0-9]+)" + MERIDIAN),
				&phraseReader::readWritten},
			{anchored("[Tt]" + HOUR), &phraseReader::readWritten},
			{anchored("[Tt]?" + HOUR + "[:.]" + MINUTE + "(?:[:.]" + SECOND + "(?<f>\\.[0-9]+)?)?"), &phraseReader::readWritten},
			{anchored("[Tt]?" + HOUR_PAIR + MINUTE_PAIR), &phraseReader::readFourDigits},
			{anchored("[Tt]?" + HOUR_PAIR + MINUTE_PAIR + SECOND_PAIR), &phraseReader::readWritten},
			{anchored(MONTH + "/" + DAY + "(?:/" + YEAR + ")?"), &phraseReader::readWritten},
			{anchored("(?<y>[+-]?[0-9]{4})-" + MONTH_PAIR + "-" + DAY_PAIR), &phraseReader::readWritten},
			{anchored(WHOLE_YEAR + "/" + MONTH_PAIR + "/" + DAY_PAIR + "/?"), &phraseReader::readWritten},
			{anchored(WHOLE_YEAR + "/" + MONTH + "/" + DAY), &phraseReader::readWritten},
			{anchored("(?<y>[+-][0-9]{5,19})-" + MONTH_PAIR + "-" + DAY_PAIR), &phraseReader::readWritten},
			{anchored(WHOLE_YEAR + "-" + MONTH), &phraseReader::readWritten},
			{anchored(YEAR + "-" + MONTH + "-" + DAY), &phraseReader::readWritten},
			{anchored(DAY + "[ \\t.-]*" + MONTH_NAME + "[ \\t.-]*" + YEAR), &phraseReader::readWritten},
			{anchored(DAY + "[.\\t-]" + MONTH + "[.-]" + WHOLE_YEAR), &phraseReader::readWritten},
			{anchored(DAY + "[.\\t]" + MONTH + "\\.(?<y>[0-9]{2})"), &phraseReader::readWritten},
			{anchored(MONTH_NAME + "[ .\\t-]*" + WHOLE_YEAR), &phraseReader::readWritten},
			{anchored(WHOLE_YEAR + "[ .\\t-]*" + MONTH_NAME), &phraseReader::readWritten},
			{anchored(MONTH_NAME + "[ .\\t-]*" + DAY + "[,.stndrh\\t ]+" + YEAR), &phraseReader::readWritten},
			{anchored(DATE_NO_YEAR), &phraseReader::readWritten},
			{anchored(DAY + "[ .\\t-]*" + MONTH_NAME), &phraseReader::readWritten},
			{anchored(DAY_LONG), &phraseReader::readWritten},
			{anchored(DASHED_DAY + "T" + HOUR_PAIR + ":" + MINUTE_PAIR + ":" + SECOND_PAIR
				+ "(?<f>\\.[0-9]+)(?<z>" + OFFSET + ")?"),
				&phraseReader::readWritten},
			{anchored(DAY_LONG + "T" + HOUR + ":" + MINUTE_PAIR + ":" + SECOND_PAIR), &phraseReader::readWritten},
			{anchored(DAY_LONG + "[Tt]" + HOUR + MINUTE_PAIR + SECOND_PAIR), &phraseReader::readWritten},
			{anchored(WHOLE_YEAR + "-" + MONTH + "-" + DAY + "T" + HOUR + ":" + MINUTE + ":" + SECOND),
				&phraseReader::readWritten},
			{anchored(WHOLE_YEAR + ":" + MONTH_PAIR + ":" + DAY_PAIR + " " + HOUR_PAIR + ":" + MINUTE_PAIR + ":" + SECOND_PAIR),
				&phraseReader::readWritten},
			{anchored(WHOLE_YEAR + "[.-]?(?<d>36[0-6]|3[0-5][0-9]|[12][0-9][0-9]|0[1-9][0-9]|00[1-9])"),
				&phraseReader::readWritten},
			{anchored(WHOLE_YEAR + "-?W(?<c>5[0-3]|[1-4][0-9]|0[1-9])(?:-?(?<d>[0-7]))?"), &phraseReader::readWeek},
			{anchored(SHORT_MONTH + "-" + DAY_PAIR + "-" + YEAR), &phraseReader::readWritten},
			{anchored(YEAR + "-" + SHORT_MONTH + "-" + DAY_PAIR), &phraseReader::readWritten},
			{anchored(DAY + "/" + SHORT_MONTH + "/" + WHOLE_YEAR + ":" + HOUR_PAIR + ":" + MINUTE_PAIR + ":"
				+ SECOND_PAIR + SPACE
				+ "(?<z>" + OFFSET + ")"), &phraseReader::readWritten},
			{anchored(WHOLE_YEAR), &phraseReader::readYear},
			{anyCase("ago"), &phraseReader::readAgo},
			{anyCase("(?<u>" + DAY_WORD + "|weekdays?)"), &phraseReader::readWeekday},
			{anyCase("(?<r>next|last|previous|this)" + SPACE + "week"), &phraseReader::readWeekPhrase},
			{anyCase(ORDINAL + SPACE + "(?<u>" + UNIT + ")"), &phraseReader::readOrdinal},
			{anchored("(?<n>" + MONTH_WORD + ")"), &phraseReader::readMonth},
			{anchored(ZONE), &phraseReader::readZonePhrase},
			{anchored(DATE_NO_YEAR + HALF_DAY_HOUR + "[:.]" + MINUTE_PAIR + SPACE + "?" + MERIDIAN), &phraseReader::readWritten},
			{anchored(DATE_NO_YEAR + HALF_DAY_HOUR + "[:.]" + MINUTE + "[:.]" + SECOND_PAIR + SPACE + "?" + MERIDIAN),
				&phraseReader::readWritten},
			{anchored(DATE_AND_HOUR + MINUTE + "(?::" + SECOND + ")?"), &phraseReader::readWritten},
			{anchored(DATE_AND_HOUR + MINUTE + "[:.]" + SECOND_PAIR + "(?=" + SPACE + "?" + ZONE + ")"),
				&phraseReader::readWritten},
			{anyCase("(?<c>[+-]*[ \\t]*[0-9]+)" + SPACE + "?(?<u>" + UNIT + "|week)"), &phraseReader::readAmount},
			{anchored(SHORT_AMOUNT), &phraseReader::readAmount},
			{anchored("[.,\\x00\\n]|" + SPACE), &phraseReader::readNow},
			// The last, as looking for a name may read every zone file: it gets only words no other form takes whole.
			{anyCase(ZONE_NAME), &phraseReader::readZonePhrase, true},
		};
		return forms;
	}

	void phraseReader::readAll(std::size_t size) {
		std::size_t at = 0;
		while(at < size) {
			std::optional<regex::match> longest;
			const form* chosen = nullptr;
			for(const form& form : forms()) {
				std::optional<regex::match> found = regex::first(form.pattern, subject, at);
				if(!found || (longest && found->length() <= longest->length())) continue;
				if(form.isZoneName && zoneLookup::canonicalName((*found)[0]).empty()) continue;
				longest = std::move(found);
				chosen = &form;
			}
			const bool hadTime = date.times > 0;
			if(chosen != nullptr) (this->*chosen->read)(*longest);
			// Only a time of day may follow its date without a gap, as in 20261208101500. PHP reads "99999999999999 days"
			// as the year 9999 and 9999999999 days.
			const bool cutsNumber = isWithinNumber(at) && (hadTime || date.times == 0);
			if(chosen == nullptr || isRefused || cutsNumber || !isWithinReach(date)) {
				check.stoppedAt = at;
				return;
			}
			at = longest->end();
		}
	}

	bool phraseReader::isWithinNumber(std::size_t at) const {
		return at > 0 && text::isDigits(std::string_view(subject).substr(at - 1, 2));
	}

	void phraseReader::judge() {
		const long long month = date.month.value_or(0);
		const long long day = date.day.value_or(0);
		const bool isDate = month >= 1 && month <= 12 && day >= 1 && day <= daysInMonth(date.year.value_or(ANY_YEAR), month);
		const bool isTime = date.hour.value_or(0) >= 0 && date.hour.value_or(0) <= 23
			&& date.minute <= 59 && date.second <= 59;
		if(date.hasDate && !isDate) {
			check.warnings.push_back("there is no such date");
		} else if(date.times > 0 && !isTime) {
			check.warnings.push_back("there is no such time");
		} else {
			judgeWeekday();
		}
	}

	// "Mon, 08 Dec 2026" names a tuesday; read as a phrase it would be the monday after.
	void phraseReader::judgeWeekday() {
		if(!date.bareWeekday || date.isCounted || !date.hasDay || !date.year) return;
		const long long actual = weekdayOf(*date.year, *date.month, *date.day);
		if(actual == *date.bareWeekday) return;
		check.warnings.push_back(text::format("%04lld-%02lld-%02lld is a ", *date.year, *date.month, *date.day)
			+ WEEKDAYS[static_cast<std::size_t>(actual)] + ", not a "
			+ WEEKDAYS[static_cast<std::size_t>(*date.bareWeekday)]);
	}

	long long phraseReader::numberOf(const regex::match& found, const std::string& group) {
		return text::toInteger(found.named(group));
	}

	void phraseReader::clearTime() {
		date.times = 0;
		date.hour = 0;
		date.minute = 0;
		date.second = 0;
		date.microsecond = 0;
	}

	// A day begins at midnight, unless its time was written before it, as in "9am tomorrow".
	void phraseReader::startDay() {
		if(date.times == 0) clearTime();
	}

	// "12:00 noon" and "12:00 midnight" say one time twice, and any other time beside such a word another one.
	bool phraseReader::contradictsTwelve() const {
		return date.hour.value_or(0) % 12 != 0 || date.minute != 0 || date.second != 0;
	}

	void phraseReader::takeDate(const regex::match& found) {
		if(date.hasDate) isRefused = true;
		date.hasDate = true;
		date.month = 1;
		if(!found.named("m").empty()) date.month = numberOf(found, "m");
		if(!found.named("n").empty()) date.month = monthNumber(text::lower(found.named("n")));
		date.day = 1;
		if(!found.named("d").empty()) {
			date.day = numberOf(found, "d");
			date.hasDay = true;
		}
		const std::string& year = found.named("y");
		if(year.empty()) return;
		date.year = numberOf(found, "y");
		if(year.size() >= 4) return;
		if(*date.year < 70) {
			*date.year += 2000;
		} else if(*date.year < 100) {
			*date.year += 1900;
		}
	}

	void phraseReader::takeTime(const regex::match& found) {
		if(date.times > 0) isRefused = true;
		clearTime();
		date.times = 1;
		date.hour = numberOf(found, "h");
		date.minute = numberOf(found, "i");
		date.second = numberOf(found, "s");
		if(!found.named("f").empty()) date.microsecond = fractionMicroseconds(found.named("f"));
		const std::string meridian = text::lower(found.named("a"));
		if(meridian == "a" && *date.hour == 12) date.hour = 0;
		if(meridian == "p" && *date.hour != 12) *date.hour += 12;
	}

	void phraseReader::takeZone(const std::string& written) {
		check.namesZone = true;
		date.zone = readZone(written);
		check.shared = sharedZoneOf(written);
		if(!date.zone) isRefused = true;
	}

	void phraseReader::readWritten(const regex::match& found) {
		if(!found.named("d").empty() || !found.named("y").empty()) takeDate(found);
		if(!found.named("h").empty()) takeTime(found);
		if(!found.named("z").empty()) takeZone(found.named("z"));
	}

	void phraseReader::readMonth(const regex::match& found) {
		if(date.hasDate) isRefused = true;
		date.hasDate = true;
		date.month = monthNumber(text::lower(found.named("n")));
		date.day = 1;
	}

	void phraseReader::readYear(const regex::match& found) {
		date.year = numberOf(found, "y");
	}

	void phraseReader::readFourDigits(const regex::match& found) {
		if(date.times == 0) {
			date.hour = numberOf(found, "h");
			date.minute = numberOf(found, "i");
			date.second = 0;
		} else if(date.times == 1) {
			date.year = text::toInteger(found.named("h") + found.named("i"));
		} else {
			isRefused = true;
		}
		date.times++;
	}

	void phraseReader::readWeek(const regex::match& found) {
		if(date.hasDate) isRefused = true;
		date.hasDate = true;
		date.year = numberOf(found, "y");
		date.month = 1;
		date.day = 1;
		long long day = 1;
		if(!found.named("d").empty()) day = numberOf(found, "d");
		long long beforeWeekOne = weekdayOf(*date.year, 1, 1);
		if(beforeWeekOne > 4) beforeWeekOne -= 7;
		date.shift.days += (numberOf(found, "c") - 1) * 7 + day - beforeWeekOne;
		date.isCounted = true;
	}

	void phraseReader::readEpoch(const regex::match& found) {
		const std::string& digits = found.named("c");
		long long seconds = 0;
		const std::from_chars_result read = std::from_chars(digits.data(), digits.data() + digits.size(), seconds);
		if(date.zone || date.times > 0 || read.ec != std::errc() || !isWithin(seconds, FURTHEST_SECONDS)) {
			isRefused = true;
			return;
		}
		clearTime();
		date.hasDate = false;
		date.year = 1970;
		date.month = 1;
		date.day = 1;
		date.shift.seconds += seconds;
		const std::string& fraction = found.named("f");
		if(!fraction.empty()) date.shift.microseconds = fractionMicroseconds(fraction);
		if(digits[0] == '-') date.shift.microseconds *= -1;
		date.zone = namedZone{0, ""};
		check.namesZone = true;
	}

	// A second zone is passed over, with a warning unless it only names the offset before it, and a third is refused.
	void phraseReader::readZonePhrase(const regex::match& found) {
		if(!date.zone) {
			takeZone(found[0]);
			isZoneAlone = found.length() + PADDING == subject.size();
			return;
		}
		if(isNameOfOffset(found[0], *date.zone)) return;
		if(!check.warnings.empty()) isRefused = true;
		check.warnings.push_back("it names two time zones");
	}

	void phraseReader::readNow(const regex::match&) {}

	void phraseReader::readDayWord(const regex::match& found) {
		startDay();
		const std::string word = text::lower(found[0]);
		if(word == "today") return;
		date.isCounted = true;
		if(word == "yesterday") date.shift.days--;
		if(word == "tomorrow") date.shift.days++;
	}

	void phraseReader::readNoon(const regex::match&) {
		if(contradictsTwelve()) isRefused = true;
		clearTime();
		date.times = 1;
		date.hour = 12;
	}

	void phraseReader::readMidnight(const regex::match&) {
		if(contradictsTwelve()) isRefused = true;
		clearTime();
	}

	// "back of 7pm" is 19:15 and "front of 7pm" 18:45.
	void phraseReader::readQuarter(const regex::match& found) {
		takeTime(found);
		date.minute = 15;
		if(text::lower(found.named("r")) == "back") return;
		date.minute = 45;
		*date.hour -= 1;
	}

	void phraseReader::readMonthEdge(const regex::match& found) {
		date.isCounted = true;
		date.shift.edge = monthEdge::first;
		if(text::lower(found.named("r")) == "last") date.shift.edge = monthEdge::last;
	}

	void phraseReader::readWeekdayOfMonth(const regex::match& found) {
		const long long number = ordinalNumber(text::lower(found.named("r")));
		weekdayCount counting = weekdayCount::fromToday;
		if(number < 0) counting = weekdayCount::fromTomorrow;
		startDay();
		add(number, text::lower(found.named("u")), counting);
		date.shift.counted = countedDays::lastWeekdayOfMonth;
		if(number > 0) date.shift.counted = countedDays::weekdayOfMonth;
	}

	void phraseReader::readWeekday(const regex::match& found) {
		startDay();
		date.bareWeekday = weekdayNumber(text::lower(found.named("u")));
		// "weekday" alone names no day of its own and is read as monday.
		date.shift.weekday = date.bareWeekday.value_or(1);
		if(date.shift.counting != weekdayCount::withinWeek) date.shift.counting = weekdayCount::fromToday;
	}

	void phraseReader::readWeekPhrase(const regex::match& found) {
		date.isCounted = true;
		date.shift.days += ordinalNumber(text::lower(found.named("r"))) * 7;
		date.shift.counting = weekdayCount::withinWeek;
		if(!date.shift.weekday) date.shift.weekday = 1;
	}

	void phraseReader::readOrdinal(const regex::match& found) {
		const std::string unit = text::lower(found.named("u"));
		const std::string word = text::lower(found.named("r"));
		if(weekdayNumber(unit) || text::startsWith(unit, "weekday")) startDay();
		weekdayCount counting = weekdayCount::fromTomorrow;
		if(word == "this") counting = weekdayCount::fromToday;
		add(ordinalNumber(word), unit, counting);
	}

	void phraseReader::readAmount(const regex::match& found) {
		const std::string& count = found.named("c");
		long long amount = text::toInteger(text::trimLeft(count, "+- \t"));
		if(text::countOf(count, "-") % 2 == 1) amount = -amount;
		add(amount, text::lower(found.named("u")), weekdayCount::fromToday);
	}

	void phraseReader::add(long long amount, const std::string& unit, weekdayCount counting) {
		static const orderedMap<std::string, long long> SECONDS = {{"s", 1}, {"sec", 1}, {"second", 1}, {"m", 60},
			{"min", 60}, {"minute", 60}, {"h", 3600}, {"hour", 3600}};
		static const orderedMap<std::string, long long> DAYS = {{"d", 1}, {"day", 1}, {"w", 7}, {"week", 7},
			{"fortnight", 14}, {"forthnight", 14}};
		static const orderedMap<std::string, long long> MICROSECONDS = {{"ms", 1000}, {"msec", 1000}, {"millisecond", 1000},
			{"\xC2\xB5s", 1}, {"\xC2\xB5sec", 1}, {"usec", 1}, {"microsecond", 1}};
		date.isCounted = true;
		std::string single = unit;
		if(unit.size() > 1 && unit.back() == 's' && !MICROSECONDS.has(unit)) single.pop_back();
		const long long seconds = SECONDS.get(single);
		const long long days = DAYS.get(single);
		const long long microseconds = MICROSECONDS.get(single);
		// A product past the furthest time may not fit a long long.
		if(!isWithin(amount, FURTHEST_SECONDS / std::max({1LL, seconds, days, microseconds}))) {
			isRefused = true;
			return;
		}
		dateShift& shift = date.shift;
		shift.seconds += amount * seconds;
		shift.days += amount * days;
		shift.microseconds += amount * microseconds;
		if(single == "month") shift.months += amount;
		if(single == "year") shift.years += amount;
		if(single == "weekday") {
			shift.counted = countedDays::workdays;
			shift.workdays = amount;
		}
		const std::optional<long long> weekday = weekdayNumber(unit);
		if(!weekday) return;
		shift.weekday = weekday;
		shift.counting = counting;
		long long weeks = amount;
		if(amount > 0) weeks--;
		shift.weekdayDays += weeks * 7;
	}

	void phraseReader::readAgo(const regex::match&) {
		dateShift& shift = date.shift;
		shift.years = -shift.years;
		shift.months = -shift.months;
		shift.days = -shift.days;
		shift.weekdayDays = -shift.weekdayDays;
		shift.seconds = -shift.seconds;
		shift.microseconds = -shift.microseconds;
		shift.workdays = -shift.workdays;
		if(!shift.weekday) return;
		*shift.weekday = -*shift.weekday;
		if(*shift.weekday == 0) *shift.weekday = -7;
	}

	// A date on the calendar and a time of day, either of which may run past its range until settled.
	struct calendarTime {
		long long year = 0;
		long long month = 0;
		long long day = 0;
		long long seconds = 0;

		void settle() {
			const long long carriedDays = quotientBelow(seconds, DAY_SECONDS);
			seconds -= carriedDays * DAY_SECONDS;
			const long long carriedYears = quotientBelow(month - 1, 12);
			const int plainMonth = static_cast<int>(month - carriedYears * 12);
			const long long days = wallClock::daysBefore(year + carriedYears, plainMonth, 1)
				+ day - 1 + carriedDays;
			const wallClock::moment date = wallClock::at(days * DAY_SECONDS, "UTC");
			year = date.year;
			month = date.month;
			day = date.day;
		}

		long long weekday() const { return weekdayOf(year, month, day); }
	};

	void moveToEdge(calendarTime& time, monthEdge edge) {
		if(edge == monthEdge::first) time.day = 1;
		if(edge != monthEdge::last) return;
		time.day = 0;
		time.month++;
	}

	void moveToWeekday(calendarTime& time, const dateShift& shift) {
		const long long today = time.weekday();
		long long wanted = *shift.weekday;
		if(shift.counting == weekdayCount::withinWeek) {
			// The week runs from monday to sunday.
			if(today == 0 && wanted != 0) wanted -= 7;
			if(today != 0 && wanted == 0) wanted = 7;
			time.day += wanted - today;
			return;
		}
		if(wanted < 0) {
			time.day -= 7 - (-wanted - today);
			return;
		}
		long long ahead = wanted - today;
		const bool isPast = shift.weekdayDays < 0 && ahead < 0;
		const bool isTaken = shift.weekdayDays >= 0 && ahead <= -static_cast<long long>(shift.counting);
		if(isPast || isTaken) ahead += 7;
		time.day += ahead;
	}

	// Monday to friday; one started on a weekend counts from the friday before, or going back from the monday after.
	void addWorkdays(calendarTime& time, long long count) {
		const long long today = time.weekday();
		const long long rest = count % 5;
		time.day += count / 5 * 7 + rest;
		if(count > 0) {
			if(rest == 0 && today == 0) time.day -= 2;
			if(rest == 0 && today == 6) time.day -= 1;
			if(rest != 0 && today == 6) time.day += 1;
			if(rest != 0 && today != 6 && today + rest > 5) time.day += 2;
			return;
		}
		if(rest == 0 && today == 6) time.day += 2;
		if(rest == 0 && today == 0) time.day += 1;
		if(rest != 0 && today == 0) time.day -= 1;
		if(rest != 0 && today != 0 && today + rest < 1) time.day -= 2;
	}

	// The days, months and years of a shift; its hours and less are added once the zone's offset is known, so that two
	// hours are two hours across a clock change.
	void apply(dateShift shift, calendarTime& time) {
		const bool isInMonth = shift.counted == countedDays::weekdayOfMonth
			|| shift.counted == countedDays::lastWeekdayOfMonth;
		if(isInMonth) {
			time.day = 1;
			time.month += shift.months;
			shift.months = 0;
		}
		if(shift.counted == countedDays::lastWeekdayOfMonth) time.month++;
		moveToEdge(time, shift.edge);
		time.settle();
		if(shift.weekday) moveToWeekday(time, shift);
		time.settle();
		time.day += shift.days + shift.weekdayDays;
		time.month += shift.months;
		time.year += shift.years;
		moveToEdge(time, shift.edge);
		time.settle();
		if(shift.counted == countedDays::workdays) addWorkdays(time, shift.workdays);
		time.settle();
	}

	wallClock::moment clockAt(long long epoch, const namedZone& zone) {
		if(!zone.offset) return wallClock::at(epoch, zone.name);
		wallClock::moment moment = wallClock::at(epoch + *zone.offset, "UTC");
		moment.offset = *zone.offset;
		return moment;
	}

	// The date with what it leaves out taken from a moment of the zone's own clock.
	calendarTime filled(const writtenDate& date, const wallClock::moment& from) {
		calendarTime time;
		time.year = date.year.value_or(from.year);
		time.month = date.month.value_or(from.month);
		time.day = date.day.value_or(from.day);
		time.seconds = from.hour * 3600 + from.minute * 60 + from.second;
		if(date.hour) time.seconds = *date.hour * 3600 + date.minute * 60 + date.second;
		return time;
	}

	long long epochIn(const calendarTime& time, const std::string& zone) {
		const int hour = static_cast<int>(time.seconds / 3600);
		const int minute = static_cast<int>(time.seconds / 60 % 60);
		return wallClock::epochOf(time.year, static_cast<int>(time.month), static_cast<int>(time.day), hour, minute,
			static_cast<int>(time.seconds % 60), zone);
	}

	// A time of day the text leaves out is the clock's own, and so is its offset where a clock change has the hour twice.
	// Of an hour the text writes, the first of the two is meant, as in PHP and GNU date, whatever the time of year now.
	long long epochOn(const calendarTime& time, const writtenDate& date, const wallClock::moment& clock,
		const namedZone& zone) {
		const long long onSameOffset = epochIn(time, "UTC") - clock.offset;
		if(zone.offset) return onSameOffset;
		if(!date.hour && clockAt(onSameOffset, zone).offset == clock.offset) return onSameOffset;
		return epochIn(time, zone.name);
	}

	// What a date means before the hours and less that its text adds.
	struct placedDate {
		calendarTime time;
		namedZone zone;
		long long epoch = 0;
	};

	placedDate placed(const writtenDate& date, long long now, const std::string& zone) {
		placedDate place;
		place.zone = date.zone.value_or(namedZone{std::nullopt, zone});
		const wallClock::moment clock = clockAt(now, place.zone);
		place.time = filled(date, clock);
		apply(date.shift, place.time);
		place.epoch = epochOn(place.time, date, clock, place.zone);
		return place;
	}

	std::string clockText(long long clockSeconds) {
		return wallClock::format("x-m-d H:i:s", clockSeconds, "UTC");
	}
}

dateText::check dateText::checked(std::string_view text) {
	return phraseReader(text).check;
}

std::optional<std::string> dateText::zoneAlone(std::string_view text) {
	const phraseReader reader(text);
	if(!reader.isZoneAlone || !reader.date.zone) return std::nullopt;
	const namedZone& zone = *reader.date.zone;
	if(!zone.offset) return zone.name;
	const std::string written = wallClock::offsetZone(*zone.offset);
	if(*zone.offset % 60 != 0 || !wallClock::isZone(written)) return "";
	return written;
}

std::optional<dateText::instant> dateText::instantOf(std::string_view text, long long now, const std::string& zone) {
	const phraseReader reader(text);
	if(reader.check.stoppedAt || !reader.check.warnings.empty()) return std::nullopt;
	const writtenDate& date = reader.date;
	const long long microseconds = date.microsecond.value_or(0) + date.shift.microseconds;
	const long long carriedSeconds = quotientBelow(microseconds, SECOND_MICROSECONDS);
	return instant{placed(date, now, zone).epoch + date.shift.seconds + carriedSeconds,
		microseconds - carriedSeconds * SECOND_MICROSECONDS};
}

std::optional<long long> dateText::epochOf(std::string_view text, long long now, const std::string& zone) {
	const std::optional<instant> meant = instantOf(text, now, zone);
	if(!meant) return std::nullopt;
	return meant->epoch;
}

std::optional<long long> dateText::repeatedAt(std::string_view text, long long first, const std::string& zone) {
	const phraseReader reader(text);
	const writtenDate& date = reader.date;
	const namedZone readIn = date.zone.value_or(namedZone{std::nullopt, zone});
	if(!date.hour || readIn.offset || date.shift.seconds != 0) return std::nullopt;
	const int offsetAfter = clockAt(first + DAY_SECONDS, readIn).offset;
	const long long second = first + clockAt(first, readIn).offset - offsetAfter;
	if(second <= first || clockAt(second, readIn).offset != offsetAfter) return std::nullopt;
	return second;
}

std::optional<dateText::skippedTime> dateText::skippedIn(std::string_view text, long long now, const std::string& zone) {
	const phraseReader reader(text);
	if(reader.check.stoppedAt || !reader.check.warnings.empty()) return std::nullopt;
	const writtenDate& date = reader.date;
	const placedDate place = placed(date, now, zone);
	if(!date.hour || place.zone.offset) return std::nullopt;
	const long long written = epochIn(place.time, "UTC");
	const long long taken = place.epoch + clockAt(place.epoch, place.zone).offset;
	if(taken == written) return std::nullopt;
	return skippedTime{clockText(written), clockText(taken)};
}

std::optional<long long> dateText::epochOf(std::string_view text) {
	return epochOf(text, wallClock::now(), "");
}
