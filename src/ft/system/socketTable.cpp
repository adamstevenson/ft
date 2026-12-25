#include "socketTable.h"

#include "byteStream.h"
#include "files.h"

#include <algorithm>
#include <arpa/inet.h>
#include <array>
#include <charconv>
#include <cstring>
#include <unordered_set>

namespace {
	// The st column: a listening TCP socket, an established one, and a UDP socket with no peer.
	constexpr std::string_view LISTEN = "0A";
	constexpr std::string_view ESTABLISHED = "01";
	constexpr std::string_view UNCONNECTED = "07";
	// Columns of a /proc/net row once split at its spaces.
	constexpr std::size_t LOCAL_COLUMN = 1;
	constexpr std::size_t STATE_COLUMN = 3;
	constexpr std::size_t UID_COLUMN = 7;
	constexpr std::size_t INODE_COLUMN = 9;
	constexpr std::string_view SOCKET_LINK = "socket:[";
	constexpr std::size_t WORD_DIGITS = 8;

	using Columns = std::array<std::string_view, INODE_COLUMN + 1>;

	// The columns this reads, the last ones empty for a row that has fewer.
	Columns columnsOf(std::string_view line) {
		Columns columns;
		for(std::string_view& column : columns) {
			line.remove_prefix(std::min(line.find_first_not_of(" \n"), line.size()));
			column = line.substr(0, line.find_first_of(" \n"));
			line.remove_prefix(column.size());
		}
		return columns;
	}

	template<typename Number>
	Number numberIn(std::string_view digits, int base) {
		Number number = 0;
		std::from_chars(digits.data(), digits.data() + digits.size(), number, base);
		return number;
	}

	// /proc/net writes an address as 32-bit words, each a number in the host's own byte order.
	std::string addressOf(std::string_view digits) {
		std::array<std::uint32_t, 4> words = {};
		const std::size_t count = std::min(digits.size() / WORD_DIGITS, words.size());
		for(std::size_t index = 0; index < count; index++) {
			words[index] = numberIn<std::uint32_t>(digits.substr(index * WORD_DIGITS, WORD_DIGITS), 16);
		}
		int family = AF_INET;
		if(count > 1) family = AF_INET6;
		char shown[INET6_ADDRSTRLEN] = "";
		::inet_ntop(family, words.data(), shown, sizeof(shown));
		return shown;
	}

	void addInState(Sockets& sockets, const std::string& protocol, std::string_view state) {
		const std::unique_ptr<byteStream> table = byteStream::ofFile("/proc/net/" + protocol);
		if(!table) return;
		std::string_view line;
		table->nextLine(line);
		while(table->nextLine(line)) {
			const Columns columns = columnsOf(line);
			if(columns[STATE_COLUMN] != state || columns[INODE_COLUMN].empty()) continue;
			const std::string_view local = columns[LOCAL_COLUMN];
			const std::size_t colon = local.find(':');
			if(colon == text::npos) continue;
			sockets.push_back({protocol, addressOf(local.substr(0, colon)), numberIn<long long>(local.substr(colon + 1), 16),
				numberIn<long long>(columns[UID_COLUMN], 10), numberIn<long long>(columns[INODE_COLUMN], 10)});
		}
	}

	// ft and the shell that started it inherit their caller's open sockets, which says nothing about who serves a
	// port: along this call's own line a socket belongs to the first process holding it.
	void dropInheritedByThisCall(SocketOwners& owners) {
		const Pids own = procTable::ownLine();
		for(auto& [inode, pids] : owners) {
			const Pids holders = pids;
			std::erase_if(pids,
				[&](long long pid) { return holdsPid(own, pid) && holdsPid(holders, procTable::parentOf(pid)); });
		}
	}
}

Sockets socketTable::listening(const Strings& protocols) {
	Sockets sockets;
	for(const std::string& protocol : protocols) {
		if(text::startsWith(protocol, "udp")) {
			addInState(sockets, protocol, UNCONNECTED);
		} else {
			addInState(sockets, protocol, LISTEN);
		}
	}
	return sockets;
}

Sockets socketTable::established() {
	Sockets sockets;
	for(const std::string& protocol : TCP) addInState(sockets, protocol, ESTABLISHED);
	return sockets;
}

SocketOwners socketTable::owners(const Sockets& sockets) {
	SocketOwners owners;
	if(sockets.empty()) return owners;
	std::unordered_set<long long> wanted;
	for(const netSocket& socket : sockets) wanted.insert(socket.inode);
	for(const long long pid : procTable::pids()) {
		for(const long long descriptor : procTable::descriptors(pid).value_or(std::vector<long long>())) {
			const long long inode = inodeOf(files::linkTarget(procTable::descriptorLink(pid, descriptor)).value_or(""));
			if(inode == 0 || !wanted.contains(inode)) continue;
			Pids& holders = owners[inode];
			if(holders.empty() || holders.back() != pid) holders.push_back(pid);
		}
	}
	dropInheritedByThisCall(owners);
	return owners;
}

long long socketTable::inodeOf(const std::string& linkTarget) {
	if(!text::startsWith(linkTarget, SOCKET_LINK)) return 0;
	return text::toInteger(std::string_view(linkTarget).substr(SOCKET_LINK.size()));
}

std::string socketTable::endpoint(const netSocket& socket) {
	const std::string port = std::to_string(socket.port);
	if(text::contains(socket.address, ":")) return "[" + socket.address + "]:" + port;
	return socket.address + ":" + port;
}
