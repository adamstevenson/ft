// Command lines, charsets and time zones as people write them.
#include "encoding.h"
#include "fail.h"
#include "files.h"
#include "shellWords.h"
#include "testCase.h"
#include "testEnvironment.h"
#include "wallClock.h"

#include <cstdlib>

namespace {
	void wordsOfALine(testCase& test) {
		const std::vector<std::pair<std::string, Strings>> lines = {
			{"sort s.txt # newest last", {"sort", "s.txt"}}, {"sort s.txt # it's; done | here", {"sort", "s.txt"}},
			{"# only words", {}}, {"show HEAD~1:a#b", {"show", "HEAD~1:a#b"}},
			{"a '#' \"#b\" \\#c", {"a", "#", "#b", "#c"}},
			{"a ''#b", {"a", "#b"}}, {"echo foo\\ ", {"echo", "foo "}}, {"echo foo\\\\ ", {"echo", "foo\\"}},
			{"echo foo\\\n", {"echo", "foo"}}, {"echo foo\\", {"echo", "foo\\"}}, {"\n echo a \n", {"echo", "a"}}};
		for(const auto& [line, words] : lines) {
			const shellWords found = shellWords::of(line);
			test.same("the words of " + line, found.words, words);
			test.same("nothing in the way in " + line, found.problem(), "");
		}
		test.same("a comment ends with its line", shellWords::of("a # b\nc").words, Strings{"a", "c"});
		test.same("the break after it counts", shellWords::of("a # b\nc").syntax, "a line break");
	}

	void charsetNames(testCase& test) {
		// a, half of a pair, b, c
		const std::string wide("a\0\0\xd8" "b\0c\0", 8);
		for(const char* name : {"UTF-16LE", "utf-16le", "Utf-16Le", "UCS-2LE", "ucs-2le"}) {
			if(!encoding::knowsCharset(name)) continue;
			test.same(std::string("text after a unit that is no character, in ") + name,
				encoding::converted(wide, "UTF-8", name).value_or("not known"), "a?bc");
		}
		for(const char* name : {"UTF-8", "utf-8", "UTF8", "utf8"}) {
			if(!encoding::knowsCharset(name)) continue;
			test.same(std::string("a character cut short is one loss in ") + name,
				encoding::converted("a\xe2\x82" "b", "ISO-8859-1", name).value_or("not known"), "a?b");
		}
		for(const char* name : {"UTF-8", "utf-8"}) {
			test.same(std::string("the bytes Windows-1252 gives no character become control characters in ") + name,
				encoding::converted("a\x81", name, "cp1252").value_or("not known"), "a\xc2\x81");
		}
		const std::vector<std::pair<std::string, std::size_t>> units = {{"UTF-8", 1}, {"ISO-8859-1", 1}, {"UTF-16", 2},
			{"utf-16be", 2}, {"UTF-32", 4}, {"utf-32le", 4}, {"no charset", 1}};
		for(const auto& [name, bytes] : units) test.same("the unit of " + name, encoding::unitBytes(name), bytes);
	}

	void offsets(testCase& test) {
		const std::vector<std::pair<std::string, int>> seconds = {{"+7", 25200}, {"+07", 25200}, {"+230", 9000},
			{"-0530", -19800}, {"+2:30", 9000}, {"-05:30", -19800}, {"+14:00", 50400}, {"+00:00", 0}};
		for(const auto& [zone, offset] : seconds) {
			test.check(zone + " is a zone", wallClock::isZone(zone));
			test.same("the seconds of " + zone, wallClock::at(0, zone).offset, offset);
		}
		for(const char* zone : {"+", "+2:3", "+99:99", "+02:60", "+02:00:30", "+15", "+1234567", "+99999999999", "2",
			"+2x"}) {
			test.check(std::string(zone) + " is none", !wallClock::isZone(zone));
		}
	}

	void zoneOfDates(testCase& test) {
		test.write("f.txt", "");
		test.setTime("f.txt", 0);
		const auto listed = [&](const std::string& zone) {
			return test.ft({"find", "f.txt"}, {.environment = testEnvironment::with({{"FT_ZONE", zone}})});
		};
		for(const std::string zone : {"+02:00", "AAA-2", "AAA-1BBB,0/0,364/24", "<+02>-2"}) {
			test.answers("dates are shown in the FT_ZONE " + zone, listed(zone), FT_OK, "1970-01-01 02:00");
		}
		for(const std::string zone : {"Not/AZone", "+2:3", "America", "US/Estern"}) {
			test.answers("an FT_ZONE that is none is no other zone", listed(zone), FT_ERROR,
				"FT_ZONE names no time zone: '" + zone + "'");
		}
	}

	// TZ as the C library reads it: a name, a rule, or the path of a zone's file, with or without a colon before it.
	void zoneOfTheMachine(testCase& test) {
		test.makeLink("/usr/share/zoneinfo/Asia/Tokyo", "localtime");
		const std::string unnamed = test.pathOf("own zone");
		test.write("own zone", files::read("/usr/share/zoneinfo/Asia/Tokyo").value_or(""));
		const std::vector<std::pair<std::string, std::string>> zones = {{"Asia/Tokyo", "Asia/Tokyo"},
			{":Asia/Tokyo", "Asia/Tokyo"}, {"JST-9", "JST-9"}, {"", "UTC"}, {":", "UTC"},
			{"/usr/share/zoneinfo/Asia/Tokyo", "Asia/Tokyo"}, {":" + test.pathOf("localtime"), "Asia/Tokyo"},
			{unnamed, unnamed}, {"Mars/City", "UTC"}, {test.pathOf("no such file"), "UTC"}};
		for(const auto& [set, zone] : zones) {
			testEnvironment::set("TZ", set);
			test.same("the zone of TZ=" + set, wallClock::machineZone(), zone);
		}
	}

	void keptZone(testCase& test) {
		constexpr long long SUMMER = 1782900000;
		testEnvironment::set("TZ", "Asia/Tokyo");
		const auto inNewYork = [] { return wallClock::format("c T", SUMMER, "America/New_York"); };
		const std::string expected = inNewYork();
		{
			const wallClock::keptZone kept("America/New_York");
			test.same("a date in the zone that is kept", inNewYork(), expected);
			test.same("one in another", wallClock::format("H:i", SUMMER, "Asia/Tokyo"), "19:00");
			test.same("does not end it", std::string(std::getenv("TZ")), ":America/New_York");
		}
		test.same("TZ is what it was", std::string(std::getenv("TZ")), "Asia/Tokyo");
		testEnvironment::unset("TZ");
		{ const wallClock::keptZone kept("America/New_York"); }
		test.check("and stays unset where it was", std::getenv("TZ") == nullptr);
	}

	const testGroup GROUP("support", {{"words of a line", wordsOfALine}, {"names of charsets", charsetNames},
		{"offsets", offsets}, {"the zone of dates", zoneOfDates}, {"the zone of the machine", zoneOfTheMachine},
		{"a zone that is kept", keptZone}});
}
