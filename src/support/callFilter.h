#pragma once
#include <string>

// The kernel's seccomp: calls refused to this process and to all it starts, for good. It covers what the file walls do
// not see: sockets, input typed into a terminal, the keys the kernel holds for the user, and memory and queues shared
// by a number or a name.
namespace callFilter {
	// Why it cannot be had here, '' when it can.
	std::string missing();
	// For the calling thread, which has to have no_new_privs. With the network a program gets sockets for IP and the
	// kernel's own list of interfaces, but never a Unix socket: those of Docker and of the user's service manager
	// start any program outside. Pairs of connected sockets stay, except of datagram sockets, whose ends can send to
	// others.
	void raise(bool hasNetwork);
}
