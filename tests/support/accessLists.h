#pragma once
#include <string>
#include <sys/types.h>

// Access control lists as the kernel keeps them, since setfacl is not on every machine.
namespace accessLists {
	constexpr const char* ACCESS = "system.posix_acl_access";
	constexpr const char* DEFAULT_FOR_NEW = "system.posix_acl_default";
	constexpr int READ = 4;
	constexpr int WRITE = 6;
	constexpr int ENTER = 7;

	// The owner may do anything, this user what the bits say, and the group and everyone else nothing: a mode whose
	// group bits are those of the user.
	std::string letting(uid_t user, int bits);
	// Whether the file system took it.
	bool give(const std::string& path, const std::string& list, const char* name = ACCESS);
	// '' for none.
	std::string of(const std::string& path, const char* name = ACCESS);
}
