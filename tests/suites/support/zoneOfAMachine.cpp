// The zone of a machine whose /etc/localtime is no link to a named zone, and what the names and offsets of zones say.
#include "files.h"
#include "testCase.h"
#include "testEnvironment.h"
#include "wallClock.h"

namespace {
	const std::string ZONES = "/usr/share/zoneinfo/";
	const std::string TOKYO = ZONES + "Asia/Tokyo";

	std::string bytesOf(testCase& test, const std::string& path) {
		const std::string bytes = files::read(path).value_or("");
		if(!text::startsWith(bytes, "TZif")) test.stop("no zone in " + path);
		return bytes;
	}

	// As in a container whose /etc/localtime is copied or mounted from its host.
	void copiedLocaltime(testCase& test) {
		testEnvironment::unset("TZ");
		test.write("copied", bytesOf(test, TOKYO));
		const std::string copied = test.pathOf("copied");
		const std::string zone = wallClock::machineZone(copied);
		test.same("a copy of a zone's file is answered as its path", zone, copied);
		test.same("which is a zone for dates", wallClock::format("Y-m-d H:i T P", 0, zone), "1970-01-01 09:00 JST +09:00");
		test.same("and for the times of a clock", wallClock::epochOf(1970, 1, 1, 9, 0, 0, zone), 0);

		test.makeLink(copied, "linked");
		test.same("so is a link to one", wallClock::machineZone(test.pathOf("linked")), test.pathOf("linked"));
		test.makeLink(TOKYO, "named");
		test.same("a link to a named zone has its name", wallClock::machineZone(test.pathOf("named")), "Asia/Tokyo");

		test.write("utc", bytesOf(test, ZONES + "UTC"));
		test.write("text", "Asia/Tokyo\n");
		test.write("empty", "");
		test.makeLink(ZONES + "Mars/City", "dangling");
		for(const std::string name : {"utc", "text", "empty", "dangling", "missing"}) {
			test.same("the zone is UTC for the file: " + name, wallClock::machineZone(test.pathOf(name)), "UTC");
		}
	}

	void namesOfFiles(testCase& test) {
		const std::string bytes = bytesOf(test, TOKYO);
		test.write("zoneinfo/Office", bytes);
		test.makeLink(ZONES + "/Asia/Tokyo", "slashes");
		test.makeLink(TOKYO, "zoneinfo/Head");
		const std::string office = test.pathOf("zoneinfo/Office");
		const std::vector<std::pair<std::string, std::string>> zones = {{ZONES + "/Asia/Tokyo", "Asia/Tokyo"},
			{ZONES + "//Asia/Tokyo", "Asia/Tokyo"}, {test.pathOf("slashes"), "Asia/Tokyo"}, {office, office},
			{test.pathOf("zoneinfo/Head"), "Asia/Tokyo"}};
		for(const auto& [path, zone] : zones) {
			testEnvironment::set("TZ", path);
			test.same("the zone of TZ=" + path, wallClock::machineZone(), zone);
			test.same("has the time of the file", wallClock::format("H:i", 0, wallClock::machineZone()), "09:00");
		}
	}

	void offsetsWithSeconds(testCase& test) {
		const std::string zone = "Africa/Monrovia";
		if(!wallClock::isZone(zone)) return;
		test.same("the seconds are in the ISO time", wallClock::format("c", 0, zone), "1969-12-31T23:15:30-00:44:30");
		test.same("and in the offset without colons", wallClock::format("O", 0, zone), "-004430");
		const std::vector<std::pair<int, std::string>> offsets = {{0, "+00:00"}, {19800, "+05:30"}, {-19800, "-05:30"},
			{19815, "+05:30:15"}, {-2670, "-00:44:30"}, {-5, "-00:00:05"}};
		for(const auto& [seconds, written] : offsets) {
			test.same("the offset of " + std::to_string(seconds) + " seconds", wallClock::offsetZone(seconds), written);
		}
	}

	void listedOnce(testCase& test) {
		const Strings& names = wallClock::allZoneNames();
		const Strings& again = wallClock::allZoneNames();
		test.check("the zones are listed once", &names == &again);
		for(const std::string name : {"UTC", "Asia/Tokyo", "US/Eastern"}) {
			test.check(name + " is listed", text::isOneOf(name, names));
		}
	}

	const testGroup GROUP("support", {{"a copied /etc/localtime", copiedLocaltime}, {"names of zone files", namesOfFiles},
		{"offsets with seconds", offsetsWithSeconds}, {"zones listed once", listedOnce}});
}
