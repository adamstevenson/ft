#include "accessList.h"

#ifdef __linux__
#include "files.h"

#include <cerrno>
#include <optional>
#include <sys/xattr.h>
#include <vector>

namespace {
	// Linux stores no attribute larger than this.
	constexpr std::size_t MOST_BYTES = 65536;

	// Only a folder has a default list.
	std::vector<const char*> namesFor(const std::string& path) {
		if(files::isFolder(path)) return {"system.posix_acl_access", "system.posix_acl_default"};
		return {"system.posix_acl_access"};
	}

	// Whether the last call failed only because there is no list, or no lists on this file system.
	bool isForNone() {
		return errno == ENODATA || errno == ENOTSUP;
	}

	bool succeeded(bool isDone) {
		if(!isDone) files::setSystemProblem();
		return isDone;
	}

	// '' for none, nothing when it cannot be read.
	std::optional<std::string> listOf(const std::string& path, const char* name) {
		std::string list(MOST_BYTES, '\0');
		const ssize_t size = ::getxattr(path.c_str(), name, list.data(), list.size());
		if(!succeeded(size >= 0 || isForNone())) return std::nullopt;
		if(size < 0) return "";
		list.resize(static_cast<std::size_t>(size));
		return list;
	}

	bool give(const std::string& path, const char* name, const std::string& list) {
		return succeeded(::setxattr(path.c_str(), name, list.data(), list.size(), 0) == 0);
	}

	bool take(const std::string& path, const char* name) {
		return succeeded(::removexattr(path.c_str(), name) == 0 || isForNone());
	}
}

bool accessList::copy(const std::string& from, const std::string& to) {
	for(const char* name : namesFor(from)) {
		const std::optional<std::string> list = listOf(from, name);
		if(!list || (list->empty() && !take(to, name))) return false;
	}
	return copyWhereGiven(from, to);
}

bool accessList::copyWhereGiven(const std::string& from, const std::string& to) {
	for(const char* name : namesFor(from)) {
		const std::optional<std::string> list = listOf(from, name);
		if(!list || (!list->empty() && !give(to, name, *list))) return false;
	}
	return true;
}
#else
bool accessList::copy(const std::string&, const std::string&) {
	return true;
}

bool accessList::copyWhereGiven(const std::string&, const std::string&) {
	return true;
}
#endif
