#include "accessLists.h"

#include <cstdint>
#ifdef __linux__
#include <sys/xattr.h>
#endif

namespace {
	constexpr std::uint32_t NOBODY = 0xFFFFFFFF;
	constexpr int OWNER = 1;
	constexpr int NAMED_USER = 2;
	constexpr int GROUP = 4;
	constexpr int MASK = 16;
	constexpr int OTHERS = 32;

	std::string littleEndian(std::uint32_t number, int bytes) {
		std::string text;
		for(int byte = 0; byte < bytes; byte++) text += static_cast<char>(number >> 8 * byte & 0xFF);
		return text;
	}

	std::string entry(int who, int bits, std::uint32_t id) {
		return littleEndian(static_cast<std::uint32_t>(who), 2) + littleEndian(static_cast<std::uint32_t>(bits), 2)
			+ littleEndian(id, 4);
	}
}

std::string accessLists::letting(uid_t user, int bits) {
	constexpr std::uint32_t VERSION = 2;
	return littleEndian(VERSION, 4) + entry(OWNER, ENTER, NOBODY) + entry(NAMED_USER, bits, user)
		+ entry(GROUP, 0, NOBODY) + entry(MASK, bits, NOBODY) + entry(OTHERS, 0, NOBODY);
}

#ifdef __linux__
bool accessLists::give(const std::string& path, const std::string& list, const char* name) {
	return ::setxattr(path.c_str(), name, list.data(), list.size(), 0) == 0;
}

std::string accessLists::of(const std::string& path, const char* name) {
	std::string list(65536, '\0');
	const ssize_t size = ::getxattr(path.c_str(), name, list.data(), list.size());
	if(size <= 0) return "";
	list.resize(static_cast<std::size_t>(size));
	return list;
}
#else
bool accessLists::give(const std::string&, const std::string&, const char*) {
	return false;
}

std::string accessLists::of(const std::string&, const char*) {
	return "";
}
#endif
