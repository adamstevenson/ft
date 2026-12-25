#include "hiddenPath.h"

#include <cerrno>
#include <cstring>
#include <sys/stat.h>

std::string hiddenPath::because(const std::string& path) {
	struct stat found;
	if(::stat(path.c_str(), &found) == 0 || errno == ENOENT || errno == ENOTDIR) return "";
	return std::strerror(errno);
}
