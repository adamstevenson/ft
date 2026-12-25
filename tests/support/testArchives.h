#pragma once
#include <string>
#include <string_view>
#include <vector>

#include <sys/stat.h>

// Archives as other programs make them, the odd ones ft makes none of among them.
namespace testArchives {
	struct zipMember {
		// "a/" for a folder.
		std::string name;
		std::string content = "";
		// With the bits of its kind: S_IFLNK | 0777 makes a link whose content is its target. 0 gives none, as a zip
		// made on DOS has none.
		mode_t mode = 0;
		bool isStored = false;
	};
	// False when it cannot be written.
	bool writeZip(const std::string& path, const std::vector<zipMember>& members);

	std::string gzip(std::string_view content, int level = 6);

	struct tarMember {
		std::string name;
		std::string content = "";
		// '0' for a file, '5' a folder, '2' a link, '1' a hard link.
		char kind = '0';
		std::string linkTarget = "";
		mode_t mode = 0644;
		long long modified = 0;
	};
	// One member's header and content, for a tar put together by hand; its end is tarEnd().
	std::string tarBlocks(const tarMember& member);
	std::string tarEnd();
}
