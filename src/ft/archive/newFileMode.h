#pragma once
#include <sys/types.h>

// The mode a file made by this process gets.
class newFileMode {
public:
	// The mode less what the umask keeps from others, as open() and mkdir() give it.
	static mode_t allowed(mode_t mode);
	// The mode an archive records, as tar gives it: whole to root, to anyone else less the umask.
	static mode_t extracted(mode_t mode);
};
