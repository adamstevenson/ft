#pragma once
#include <memory>
#include <string>

// One thing ft wait waits for. It takes its starting state when made, isMet() is polled, and the two texts
// finish the met and the timed-out sentences.
class waitCondition {
public:
	using Made = std::unique_ptr<waitCondition>;

	virtual ~waitCondition() = default;
	virtual bool isMet() = 0;
	virtual std::string metText() const = 0;
	virtual std::string pendingText() const = 0;
	// The text of the thing waited for, when it is small enough to show on the spot (a marker file, a health page),
	// which saves the read that would follow the wait; '' for one that is not, or has none.
	virtual std::string artifact() const { return ""; }

	static Made pathAppears(const std::string& path);
	static Made pathGone(const std::string& path);
	static Made pathChanges(const std::string& path);
	static Made portListens(long long port);
	static Made portFrees(long long port);
	static Made pidExits(long long pid);
	static Made processAppears(const std::string& rawPattern);
	static Made processGone(const std::string& rawPattern);
	// Only a line added after the wait began, as `tail -f log | grep -m1` sees it.
	static Made lineAddedTo(const std::string& path, const std::string& rawPattern);
	static Made lineAnywhereIn(const std::string& path, const std::string& rawPattern);
	// The url answers a GET with this status, or for 0 with any 2xx or 3xx: a server that is up, not merely
	// listening. No look at it outlasts the seconds of the wait. Needs fullProgram::require().
	static Made httpAnswers(const std::string& url, long long status, double timeout);
};
