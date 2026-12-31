#pragma once
#include "files.h"

#include <string>

// A file this process made and must not leave behind: it is removed with this object, and when SIGTERM, SIGINT or
// SIGHUP ends the process. Several threads may make such files at once.
class temporaryFile {
public:
	// A new empty file named prefix plus six characters; path() is '' when it cannot be made, the reason in
	// files::lastProblem().
	explicit temporaryFile(const std::string& prefix, const std::string& folder = files::temporaryFolder());
	// For a path where the file is still to be made.
	static temporaryFile at(const std::string& path);
	~temporaryFile();
	temporaryFile(const temporaryFile&) = delete;
	temporaryFile& operator=(const temporaryFile&) = delete;

	const std::string& path() const { return ownPath; }
	// The file has its place under another name, so there is none to remove.
	void forget();

	// Removes every file of this process, before another program takes its place.
	static void removeAll();
	// Removes them, then ends the process by the signal. A handler may call it, as it takes no mutex.
	[[noreturn]] static void removeAllAndEnd(int signal);

private:
	struct plannedPath {
		const std::string& path;
	};

	explicit temporaryFile(const plannedPath& planned);
	void list() const;

	std::string ownPath;
};
