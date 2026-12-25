#include "hostNames.h"

#include "files.h"
#include "orderedMap.h"
#include "programRun.h"
#include "regex.h"
#include "wallClock.h"
#include "wording.h"

namespace {
	constexpr double LOOKUP_SECONDS = 5;
	const std::string SPACES = "~\\s+~";
}

systemResolver::lookedUp systemResolver::lookup(const std::string& name) {
	const double started = wallClock::preciseNow();
	const programRun::captured run = programRun::capture({"getent", "ahosts", "--", name}, "", LOOKUP_SECONDS);
	orderedMap<std::string, bool> addresses;
	for(const std::string& line : text::split("\n", run.output)) {
		const std::string address = regex::split(SPACES, text::trim(line))[0];
		if(!address.empty()) addresses[address] = true;
	}
	return {addresses.keys(), duration::millisecondsSince(started)};
}

Strings hostsFile::addresses(const std::string& name) {
	orderedMap<std::string, bool> addresses;
	for(const std::string& line : text::split("\n", files::read("/etc/hosts").value_or(""))) {
		Strings fields = regex::split(SPACES, text::trim(text::split("#", line, 2)[0]));
		const std::string address = fields[0];
		fields.erase(fields.begin());
		if(text::isOneOf(name, text::split(" ", text::lower(text::join(" ", fields))))) addresses[address] = true;
	}
	return addresses.keys();
}
