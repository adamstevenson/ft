#pragma once
#include <optional>
#include <string>
#include <vector>

// The resource limits a process runs under, as /proc/<pid>/limits words them.
class processLimits {
public:
	static constexpr const char* UNLIMITED = "unlimited";

	struct limit {
		// "open files", "stack size".
		std::string name;
		std::string soft;
		std::string hard;
		// '' for a plain count.
		std::string unit;

		bool operator==(const limit& other) const = default;
	};

	// Nothing when they cannot be read, the reason in files::lastProblem().
	static std::optional<std::vector<limit>> of(long long pid);
	// "limits cpu time soft 450 seconds, hard 900 seconds, not its parent's (ft_limits pid=N)": the limits a process
	// was started under that its parent does not have, since a limit set at launch (ulimit, a service file,
	// setrlimit) is invisible in its command line and config; '' when every limit is its parent's.
	static std::string detailFact(long long pid, long long parent);
};
