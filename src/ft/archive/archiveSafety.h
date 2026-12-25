#pragma once
#include "archiveReader.h"
#include "folderTrail.h"
#include "nameSet.h"
#include "orderedMap.h"

#include <string>

// Member names as paths inside the folder an archive extracts into.
class archivePath {
public:
	static bool isAbsolute(const std::string& name);
	// Archives made on Windows separate with backslashes, so a .. between them climbs as well.
	static bool climbs(const std::string& name);
	// The link that a link at name pointing at target passes through, or ''. What a .. after it leads to is
	// for that other link to say. The trail starts at the top folder.
	static std::string linkOnTheWay(const std::string& name, const std::string& target, folderTrail& trail);
	// Whether a link at name pointing at target resolves inside the folder extracted into.
	static bool linkStaysInside(const std::string& name, const std::string& target);
	// The archive name a link at name leads to, its . and .. folded away; for a link that stays inside.
	static std::string linkDestination(const std::string& name, const std::string& target);
};

// Why extract refuses an entry of an archive wherever it extracts: a NUL byte, at which the system would end a name or
// a target that was looked at whole, an absolute name, a .. segment, a path through a link or a file the archive makes,
// a link leading outside the folder, through another link or along a target longer than the system takes, or a link
// that cannot be made, as it has no target or no name of its own.
class archiveSafety {
public:
	explicit archiveSafety(const archiveEntries& entries);

	// '' for an entry that is safe. outside says where a link leading out would point: "outside out".
	std::string reason(const archiveEntry& entry, const std::string& outside) const;
	// Each refused entry's name => why.
	static orderedMap<std::string, std::string> refusals(const archiveEntries& entries);

private:
	// The names of the links the archive makes, and those that are a file once all is extracted.
	nameSet links;
	nameSet files;

	// The same for the entry's own name, and for what a link or a hard link itself is like.
	std::string nameReason(const std::string& name) const;
	static std::string linkReason(const archiveEntry& entry);
};
