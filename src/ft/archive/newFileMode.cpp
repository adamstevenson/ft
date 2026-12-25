#include "newFileMode.h"

#include <sys/stat.h>
#include <unistd.h>

mode_t newFileMode::allowed(mode_t mode) {
	// Reading the umask takes setting it.
	const mode_t kept = ::umask(0);
	::umask(kept);
	return mode & ~kept;
}

mode_t newFileMode::extracted(mode_t mode) {
	if(::geteuid() == 0) return mode;
	return allowed(mode);
}
