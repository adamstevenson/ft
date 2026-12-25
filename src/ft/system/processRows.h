#pragma once
#include "commandPattern.h"
#include "procTable.h"

#include <string>
#include <vector>

// What every view of the process table shares.
struct processView {
	commandPattern pattern;
	std::size_t clip = 0;
	std::size_t limit = 0;
	// With what /proc knows beyond the row beneath each.
	bool isDetailed = false;
};

// A process a view lists, and what of it the view's pattern matched (see commandPattern::matchedBy).
struct listedProcess {
	runningProcess process;
	std::string matched;
};

using ListedProcesses = std::vector<listedProcess>;

// The process table as ps prints it.
class processRows {
public:
	// " (1 by argv, 2 by pid, 3 by working directory)" when some process matched other than by its command line, '' when
	// every one matched by its command line.
	static std::string matchedWhereWords(const ListedProcesses& processes);
	// The table, oldest first, capped at the view's limit.
	static void print(ListedProcesses processes, const processView& view);
	// What a pipe step reads of a process: pid, parent, state, age and CPU in seconds, resident bytes, start time and
	// the whole command line, tab-separated.
	static std::string record(const runningProcess& process);
};
