#pragma once
#include "socketTable.h"

#include <map>
#include <string>
#include <vector>

// The sockets listening on one port and the processes holding them, told in one sentence. Several processes with
// sockets of their own on one address and protocol are called out: SO_REUSEPORT splits connections between them, so an
// old server left running answers half the requests.
class portHolders {
public:
	// One protocol, address and holder. The pid is 0 when the holder is not visible to this user.
	struct row {
		std::string protocol;
		std::string address;
		// The address and the port.
		std::string endpoint;
		long long port = 0;
		long long pid = 0;
		// Every process that has one of its sockets open: the holder, and those it handed the socket to.
		Pids holders;
		long long sockets = 0;
		// As shown: clipped, with how many forked processes share the socket.
		std::string command;
		// Whole, '' when the owner is not visible or has exited.
		std::string commandLine;
	};

	static portHolders onPort(long long port, const Strings& protocols);
	// The same for each of several ports, in their order, from one pass over the process table.
	static std::vector<portHolders> onPorts(const std::vector<long long>& ports, const Strings& protocols);
	// Whether anything listens on the port, read from /proc/net alone, which is cheap enough to poll.
	static bool anyListening(long long port, const Strings& protocols);
	// Every listening port, lowest first, from one pass over the process table.
	static std::map<long long, portHolders> everyPort();
	// Of the pids holding a socket, the one whose parent does not, so the workers a pre-forking server hands its
	// socket to count as that server. 0 when no holder is visible to this user.
	static long long holderAmong(const Pids& pids);

	bool isHeld() const { return !held.empty(); }
	std::size_t socketCount() const { return held.size(); }
	// "port 9001: listening on 0.0.0.0 (tcp), pid 1234 ./server" or "port 9001: nothing listening".
	std::string verdict() const;
	// "listening on 0.0.0.0 (tcp), pid 1234 ./server": where the port listens and who holds it.
	std::string holding() const;
	// The warning a listing flags a co-bound port with, or ''.
	std::string problem() const;
	std::vector<row> rows() const;
	// The pids a socket belongs to, each once, in the order of their first sockets.
	Pids visibleHolders() const;
	// Those of the sockets that no process of the family has open.
	Pids holdersOutside(const Pids& family) const;

private:
	struct heldSocket {
		netSocket socket;
		// The process the socket belongs to, 0 when none is visible.
		long long holder = 0;
		// Every process that has it open.
		Pids pids;
	};

	long long port;
	std::vector<heldSocket> held;

	portHolders(long long port, const Sockets& sockets, const SocketOwners& owners);
	static std::map<long long, portHolders> byPort(const Sockets& sockets);
	// Fills in the row's command and command line.
	static void describeHolder(const heldSocket& found, row& described);
	Strings addresses() const;
	std::string holders() const;
	// visibleHolders, and 0 when a holder is not visible.
	Pids holderPids() const;
	// The processes with a socket of the transport on an address where another process has one of its own.
	Pids coBoundOver(const std::string& transport) const;
	// "co-bound by 2 processes ..." with their pids, or ''.
	std::string coBoundText() const;
};
