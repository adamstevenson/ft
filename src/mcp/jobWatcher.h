#pragma once
#include <string>

// ft_job's watcher, one per job: this program started again as ft-mcp --watch-job <folder>, in a session of its own, so
// it and the program it starts outlive the server that started them. It runs the program job.json names, with stdout
// and stderr appended to output.log, writes the program's pid and its start time to the pid file, waits, and records
// how the program ended in ended.json: the only way ft_job learns an exit code or a signal it cannot wait for itself.
class jobWatcher {
public:
	static constexpr const char* ARGUMENT = "--watch-job";

	// Starts the watcher of a job's folder. Its own messages go to the job's log.
	static void launch(const std::string& folder);
	// The watcher itself; its exit code.
	static int watch(const std::string& folder);
};
