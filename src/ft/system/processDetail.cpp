#include "processDetail.h"

#include "files.h"
#include "ftReport.h"
#include "openFiles.h"
#include "portHolders.h"
#include "processEnvironment.h"
#include "processLimits.h"
#include "regex.h"
#include "shownPath.h"
#include "toolMentions.h"
#include "wording.h"

#include <algorithm>

namespace {
	// Open files listed per process; a run rarely holds more that matter.
	constexpr std::size_t MOST_FILES = 10;
	constexpr std::size_t HOLDER_CLIP = 160;
	const std::string INDENT = "          ";
	// Descriptors that are not files on disk: devices, /proc, and memfd memory.
	const std::string NOT_FILES = "~^/(dev/|proc/|memfd:)~";
	// A port a command line names: after a word ending in "port" (--port 80, --port=80, -port 80) or a colon.
	const std::string NAMED_PORT = "~(?:port[= ]|:)(\\d{1,5})\\b~i";

	struct openDescriptor {
		long long number = 0;
		// '' when it cannot be read.
		std::string target;
	};

	using Descriptors = std::vector<openDescriptor>;

	std::optional<Descriptors> descriptorsOf(long long pid) {
		const std::optional<std::vector<long long>> numbers = procTable::descriptors(pid);
		if(!numbers) return std::nullopt;
		Descriptors descriptors;
		for(const long long number : *numbers) {
			descriptors.push_back({number, files::linkTarget(procTable::descriptorLink(pid, number)).value_or("")});
		}
		return descriptors;
	}

	// "file fd 6 append /srv/app.log", or for a deleted file the bytes it still holds: "file fd 5 rw /tmp/x
	// (deleted), 256 bytes".
	std::string fileFact(long long pid, const openDescriptor& descriptor) {
		const std::string number = std::to_string(descriptor.number);
		const std::string fact = "file fd " + number + " " + openFiles::descriptorMode(pid, number)
			+ " " + shownPath::of(descriptor.target);
		if(!text::endsWith(descriptor.target, openFiles::DELETED)) return fact;
		return fact + ", " + quantity::of(files::size(procTable::descriptorLink(pid, descriptor.number)), "byte", "bytes");
	}

	// A fact for each regular file held open, in the order of the descriptors, and one that counts those past the most.
	// Devices, pipes, sockets and /proc are left out.
	Strings fileFacts(long long pid, const Descriptors& descriptors) {
		Strings facts;
		long long leftOut = 0;
		for(const openDescriptor& descriptor : descriptors) {
			if(!text::startsWith(descriptor.target, "/") || regex::matches(NOT_FILES, descriptor.target)) continue;
			if(facts.size() == MOST_FILES) {
				leftOut++;
				continue;
			}
			facts.push_back(fileFact(pid, descriptor));
			if(!text::endsWith(descriptor.target, openFiles::DELETED)) ftReport::file(descriptor.target);
		}
		if(leftOut > 0) {
			facts.push_back(quantity::of(leftOut, "more file", "more files") + " open" + toolMentions::advice(
				"; ft_ps holding=[\"/\"] recursive=true pid=" + std::to_string(pid) + " lists them all"));
		}
		return facts;
	}
}

processDetail::processDetail()
	: children(procTable::childrenByParent()), listening(socketTable::listening(socketTable::PROTOCOLS)) {}

void processDetail::print(const runningProcess& process) {
	const std::optional<Descriptors> descriptors = descriptorsOf(process.pid);
	std::optional<std::vector<long long>> inodes;
	if(descriptors) {
		inodes.emplace();
		for(const openDescriptor& descriptor : *descriptors) inodes->push_back(socketTable::inodeOf(descriptor.target));
	}
	Strings facts = {
		"cwd " + shownPath::of(procTable::workingFolder(process.pid)),
		"threads " + std::to_string(process.threads),
		"children " + childrenWords(process.pid),
		processEnvironment::detailFact(process.pid),
		listenFact(process.command, inodes),
	};
	const std::string limits = processLimits::detailFact(process.pid, process.parent);
	if(!limits.empty()) facts.push_back(limits);
	for(const std::string& fact : fileFacts(process.pid, descriptors.value_or(Descriptors()))) facts.push_back(fact);
	std::string text;
	for(const std::string& fact : facts) text += INDENT + fact + "\n";
	ftReport::label(text);
}

std::string processDetail::childrenWords(long long pid) const {
	const auto found = children.find(pid);
	if(found == children.end()) return "none";
	Strings pids;
	for(const long long child : found->second) pids.push_back(std::to_string(child));
	return text::join(" ", pids);
}

std::string processDetail::listenFact(const std::string& command,
	const std::optional<std::vector<long long>>& heldInodes) {
	if(!heldInodes) return "listens on ? (its descriptors are not readable)";
	Strings endpoints;
	for(const netSocket& socket : listening) {
		if(socket.inode == 0 || std::find(heldInodes->begin(), heldInodes->end(), socket.inode) == heldInodes->end()) {
			continue;
		}
		const std::string endpoint = socketTable::endpoint(socket) + " (" + socket.protocol + ")";
		if(!text::isOneOf(endpoint, endpoints)) endpoints.push_back(endpoint);
	}
	if(endpoints.empty()) return "listens on nothing" + namedPortHolders(command);
	return "listens on " + text::join(", ", endpoints);
}

std::string processDetail::namedPortHolders(const std::string& command) {
	std::vector<long long> ports;
	for(const regex::match& named : regex::all(NAMED_PORT, command)) ports.push_back(text::toInteger(named[1]));
	std::string words;
	for(const netSocket& socket : listening) {
		if(std::find(ports.begin(), ports.end(), socket.port) == ports.end()) continue;
		if(!socketOwners) socketOwners = socketTable::owners(listening);
		const auto owners = socketOwners->find(socket.inode);
		if(owners == socketOwners->end() || owners->second.empty()) continue;
		const long long holder = portHolders::holderAmong(owners->second);
		words += "; port " + std::to_string(socket.port) + ", named in its command line, is held by pid "
			+ std::to_string(holder) + " ("
			+ utf8Text::middleClipped(procTable::commandLine(holder), HOLDER_CLIP) + ")";
		std::erase(ports, socket.port);
	}
	return words;
}
