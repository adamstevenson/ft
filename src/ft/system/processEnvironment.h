#pragma once
#include <map>
#include <optional>
#include <string>

// The variables a process was started with, by name.
class processEnvironment {
public:
	using Variables = std::map<std::string, std::string>;

	// Nothing when this user may not read them, the reason in files::lastProblem().
	static std::optional<Variables> of(long long pid);
	static std::size_t secretsIn(const Variables& variables);
	// ft ps detail's line: "environment 42 variables, 3 secret-shaped (ft_env pid=7)". Measured: a run read a key out
	// of a process's command line and never looked in its environment.
	static std::string detailFact(long long pid);
};
