#pragma once
#include "socketTable.h"

#include <optional>
#include <string>

// What /proc/<pid>/ knows of a process beyond its row in the table, one fact per line so an ft_pipe pipe:"files" step
// can pick out the files: working directory, threads, children, environment, the sockets it listens on, limits of its
// own and the regular files it has open. A process of another user can hide its links; they read as ?.
// The listening sockets and every process's children are read once, when it is made.
class processDetail {
public:
	processDetail();
	void print(const runningProcess& process);

private:
	std::unordered_map<long long, Pids> children;
	Sockets listening;
	// Read when a command line first names a port someone else holds.
	std::optional<SocketOwners> socketOwners;

	std::string childrenWords(long long pid) const;
	// "listens on 127.0.0.1:8080 (tcp), [::]:53 (udp6)" from the kernel's socket tables, or "listens on nothing": the
	// truth beside a command line that names a port the process may not hold.
	std::string listenFact(const std::string& command, const std::optional<std::vector<long long>>& heldInodes);
	// "; port 38361, named in its command line, is held by pid 812 (node svc.js --role gateway)" for each port the
	// command line asks for that another process serves, so the port is not taken for this one's. '' for none.
	std::string namedPortHolders(const std::string& command);
};
