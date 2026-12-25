#include "portHolders.h"

#include "wording.h"

#include <algorithm>

namespace {
	Sockets socketsOn(const std::vector<long long>& ports, const Strings& protocols) {
		Sockets sockets = socketTable::listening(protocols);
		std::erase_if(sockets, [&](const netSocket& socket) {
			return std::find(ports.begin(), ports.end(), socket.port) == ports.end();
		});
		return sockets;
	}

	std::string sharerWords(std::size_t sharers) {
		if(sharers == 0) return "";
		if(sharers == 1) return " (+1 forked process shares it)";
		return " (+" + std::to_string(sharers) + " forked processes share it)";
	}

	void addOnce(Strings& texts, const std::string& text) {
		if(!text::isOneOf(text, texts)) texts.push_back(text);
	}
}

portHolders::portHolders(long long port, const Sockets& sockets, const SocketOwners& owners) : port(port) {
	for(const netSocket& socket : sockets) {
		heldSocket found;
		found.socket = socket;
		const auto pids = owners.find(socket.inode);
		if(pids != owners.end()) {
			found.holder = holderAmong(pids->second);
			found.pids = pids->second;
		}
		held.push_back(std::move(found));
	}
}

portHolders portHolders::onPort(long long port, const Strings& protocols) {
	return onPorts({port}, protocols).front();
}

std::vector<portHolders> portHolders::onPorts(const std::vector<long long>& ports, const Strings& protocols) {
	const std::map<long long, portHolders> held = byPort(socketsOn(ports, protocols));
	std::vector<portHolders> answers;
	for(const long long port : ports) {
		const auto found = held.find(port);
		if(found == held.end()) {
			answers.push_back(portHolders(port, {}, {}));
		} else {
			answers.push_back(found->second);
		}
	}
	return answers;
}

bool portHolders::anyListening(long long port, const Strings& protocols) {
	return !socketsOn({port}, protocols).empty();
}

std::map<long long, portHolders> portHolders::everyPort() {
	return byPort(socketTable::listening(socketTable::PROTOCOLS));
}

long long portHolders::holderAmong(const Pids& pids) {
	if(pids.empty()) return 0;
	for(const long long pid : pids) {
		if(!holdsPid(pids, procTable::parentOf(pid))) return pid;
	}
	return pids[0];
}

std::map<long long, portHolders> portHolders::byPort(const Sockets& sockets) {
	const SocketOwners owners = socketTable::owners(sockets);
	std::map<long long, Sockets> grouped;
	for(const netSocket& socket : sockets) grouped[socket.port].push_back(socket);
	std::map<long long, portHolders> holders;
	for(const auto& [port, portSockets] : grouped) holders.emplace(port, portHolders(port, portSockets, owners));
	return holders;
}

std::string portHolders::verdict() const {
	const std::string opening = "port " + std::to_string(port) + ": ";
	if(!isHeld()) return opening + "nothing listening";
	return opening + holding();
}

std::string portHolders::holding() const {
	return "listening on " + text::join(", ", addresses()) + ", " + holders();
}

std::string portHolders::problem() const {
	const std::string coBound = coBoundText();
	if(coBound.empty()) return "";
	return "port " + std::to_string(port) + ": " + coBound;
}

std::vector<portHolders::row> portHolders::rows() const {
	std::vector<row> rows;
	for(const heldSocket& found : held) {
		const std::string endpoint = socketTable::endpoint(found.socket);
		const auto same = std::find_if(rows.begin(), rows.end(), [&](const row& row) {
			return row.pid == found.holder && row.protocol == found.socket.protocol && row.endpoint == endpoint;
		});
		if(same != rows.end()) {
			same->sockets++;
			same->holders.insert(same->holders.end(), found.pids.begin(), found.pids.end());
			continue;
		}
		row added = {found.socket.protocol, found.socket.address, endpoint, port, found.holder, found.pids, 1, "", ""};
		describeHolder(found, added);
		rows.push_back(std::move(added));
	}
	return rows;
}

void portHolders::describeHolder(const heldSocket& found, row& described) {
	if(found.holder == 0) {
		described.command = "owner not visible (user " + procTable::userName(found.socket.uid) + ")";
		return;
	}
	const std::optional<runningProcess> process = procTable::byPid(found.holder);
	described.command = "(exited)";
	if(process) {
		described.commandLine = process->command;
		described.command = utf8Text::clipped(process->command, procTable::CLIP);
	}
	described.command += sharerWords(found.pids.size() - 1);
}

// "0.0.0.0 (tcp)", once per address and protocol.
Strings portHolders::addresses() const {
	Strings addresses;
	for(const heldSocket& found : held) addOnce(addresses, found.socket.address + " (" + found.socket.protocol + ")");
	return addresses;
}

// Who holds the sockets, as "pid 1234 (2 sockets) ./server" per holder, or several holders with sockets of
// their own called out as co-bound.
std::string portHolders::holders() const {
	Strings texts;
	for(const long long pid : holderPids()) {
		const auto isHis = [pid](const heldSocket& found) { return found.holder == pid; };
		row described;
		describeHolder(*std::find_if(held.begin(), held.end(), isHis), described);
		std::string text;
		if(pid != 0) text = "pid " + std::to_string(pid) + " ";
		const auto sockets = std::count_if(held.begin(), held.end(), isHis);
		if(pid != 0 && sockets > 1) text += "(" + std::to_string(sockets) + " sockets) ";
		texts.push_back(text + described.command);
	}
	const std::string listed = text::join("; ", texts);
	const std::string coBound = coBoundText();
	if(coBound.empty()) return listed;
	return coBound + ": " + listed;
}

Pids portHolders::holderPids() const {
	Pids pids;
	for(const heldSocket& found : held) {
		if(!holdsPid(pids, found.holder)) pids.push_back(found.holder);
	}
	return pids;
}

Pids portHolders::visibleHolders() const {
	Pids pids = holderPids();
	std::erase(pids, 0);
	return pids;
}

Pids portHolders::holdersOutside(const Pids& family) const {
	Pids pids;
	for(const heldSocket& found : held) {
		if(found.holder == 0 || shareAPid(found.pids, family)) continue;
		if(!holdsPid(pids, found.holder)) pids.push_back(found.holder);
	}
	return pids;
}

Pids portHolders::coBoundOver(const std::string& transport) const {
	Pids pids;
	for(const heldSocket& found : held) {
		if(found.holder == 0 || !text::startsWith(found.socket.protocol, transport)) continue;
		const bool isShared = std::any_of(held.begin(), held.end(), [&](const heldSocket& other) {
			return other.holder != 0 && other.holder != found.holder && other.socket.protocol == found.socket.protocol
				&& other.socket.address == found.socket.address;
		});
		if(isShared && !holdsPid(pids, found.holder)) pids.push_back(found.holder);
	}
	return pids;
}

// The kernel shares TCP connections out between the sockets. A UDP socket may also be bound beside another with
// SO_REUSEADDR, as multicast listeners do, and then no process need be an old copy.
std::string portHolders::coBoundText() const {
	static const orderedMap<std::string, std::string> EFFECTS = {
		{"tcp", "SO_REUSEPORT splits connections between them and one may be running old code"},
		{"udp", "a datagram sent to this machine alone reaches one of them, and a multicast one reaches all"}};
	Strings texts;
	for(const auto& [transport, effect] : EFFECTS) {
		Strings pids;
		for(const long long pid : coBoundOver(transport)) pids.push_back(std::to_string(pid));
		if(pids.empty()) continue;
		texts.push_back("co-bound by " + std::to_string(pids.size()) + " processes with separate " + text::upper(transport)
			+ " sockets, so " + effect + " (pids " + text::join(", ", pids) + ")");
	}
	return text::join("; ", texts);
}
