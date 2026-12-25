#pragma once
#include <cstdint>
#include <string>

// The kernel's Landlock: the files a process can reach, held to a list. What no rule allows is refused with "Permission
// denied", also to every program it starts, and nothing takes the walls down again.
class fileWalls {
public:
	// Why this kernel cannot hold files as the sandbox asks, '' when it can.
	static std::string missing();
	// Whether it also holds signals and abstract sockets to the inside, which Linux does from 6.12 on.
	static bool holdSignals();

	fileWalls();
	~fileWalls();
	fileWalls(const fileWalls&) = delete;
	fileWalls& operator=(const fileWalls&) = delete;

	// Each takes a folder with all below it, or one file, and follows a symlink. All fail where the path cannot be
	// opened.
	void allowReading(const std::string& path) const;
	void allowWriting(const std::string& path) const;
	// For /dev/null and its like: read and written, but nothing made beside them.
	void allowDevice(const std::string& path) const;

	// Around the calling thread, for good. Asks for no_new_privs first.
	void raise() const;

private:
	int rules = -1;

	void allow(const std::string& path, std::uint64_t rights) const;
};
