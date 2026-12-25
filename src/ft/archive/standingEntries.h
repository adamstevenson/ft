#pragma once
#include "archiveReader.h"

#include <cstddef>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

// What stands of an archive's entries once all are extracted. Of several with one name, as tar -r leaves them, the last
// takes the place of those before it. A hard link has the content its name stood for when it was packed. All goes by
// index in the entries given.
class standingEntries {
public:
	explicit standingEntries(const archiveEntries& entries);

	bool isReplaced(std::size_t index) const { return replaced[index]; }
	// The file entry whose content a file or a hard link has; nothing when the archive does not hold it.
	std::optional<std::size_t> contentOf(std::size_t index) const { return contents[index]; }

private:
	std::vector<bool> replaced;
	std::vector<std::optional<std::size_t>> contents;

	void findLaterContents(const archiveEntries& entries, const std::unordered_map<std::string, std::size_t>& lastOf);
};
