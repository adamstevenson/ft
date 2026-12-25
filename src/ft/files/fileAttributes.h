#pragma once
#include <string>
#include <sys/types.h>

// Who may do what with a path.
class fileAttributes {
public:
	// "rw-r--r-- 644  alice:alice  writable". A symlink answers for its target, or for itself
	// when the target is missing.
	static std::string columns(const std::string& path);
	// The nine rwx letters, then the mode in octal: "rwxr-x--- 750". setuid, setgid and sticky show as ls shows
	// them, in the execute place: rwsr-xr-x 4755, rwxrwxrwt 1777, and S or T when execute is off.
	static std::string permissions(mode_t mode);
	static std::string userName(uid_t uid);
	static std::string groupName(gid_t gid);
};
