#pragma once
#include <string>

// A caller's pattern as it is tried on the command lines of processes. It counts those PCRE gave up on, which are
// neither a match nor none.
class commandPattern {
public:
	// What stands before the folder in matchedBy's answer.
	static inline const std::string FOLDER = "cwd ";

	// None was given: it matches every command line.
	commandPattern() = default;
	explicit commandPattern(const std::string& rawPattern);

	bool isGiven() const { return !pattern.empty(); }
	bool matches(const std::string& command);
	// 'argv' when the pattern matches the command line, 'pid' when it matches the pid whole (a list of pids asked for),
	// 'cwd /srv/app' when it matches only the working directory, '' when it matches none or was not given.
	std::string matchedBy(long long pid, const std::string& command);

	bool hasUnchecked() const { return unchecked > 0; }
	// "2 command lines could not be checked: the pattern takes too many steps on them ...".
	std::string uncheckedWords() const;
	// The same as a clause that ends a sentence, and as a note after an answer's rows; nothing when all were checked.
	std::string uncheckedClause() const;
	void noteUnchecked() const;

private:
	// Delimited, '' for none.
	std::string pattern;
	long long unchecked = 0;
};
