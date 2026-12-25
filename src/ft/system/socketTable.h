#pragma once
#include "procTable.h"
#include "text.h"

#include <string>
#include <unordered_map>
#include <vector>

struct netSocket {
	// tcp, tcp6, udp or udp6.
	std::string protocol;
	std::string address;
	long long port = 0;
	long long uid = 0;
	long long inode = 0;
};

using Sockets = std::vector<netSocket>;

// The pids holding each socket open, by its inode.
using SocketOwners = std::unordered_map<long long, Pids>;

// The sockets in /proc/net and the processes holding them, read where ss, lsof, netstat and fuser are not
// installed.
class socketTable {
public:
	static inline const Strings PROTOCOLS = {"tcp", "tcp6", "udp", "udp6"};
	static inline const Strings TCP = {"tcp", "tcp6"};
	static constexpr long long HIGHEST_PORT = 65535;

	// Every listening TCP socket and bound, unconnected UDP socket of the protocols.
	static Sockets listening(const Strings& protocols);
	static Sockets established();
	// From the socket:[inode] links in /proc/<pid>/fd. Another user's process hides its links, so a socket it
	// holds has no entry.
	static SocketOwners owners(const Sockets& sockets);
	// The inode of the socket a descriptor's link leads to, 0 for any other target.
	static long long inodeOf(const std::string& linkTarget);
	// "127.0.0.1:8080", or "[::]:8080" for an IPv6 address.
	static std::string endpoint(const netSocket& socket);
};
