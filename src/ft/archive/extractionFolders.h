#pragma once
#include "text.h"

#include <string>
#include <sys/types.h>
#include <unordered_map>
#include <vector>

// The folders an archive is extracted into, each held open from the one given down to the one in use. Each path
// answered is compared with the open folder first, so that a link put in the place of a folder in the meantime is
// noticed. Far down, where the system allows it, the path is that of the open folder itself, short at any depth.
class extractionFolders {
public:
	// The name of a folder => the mode it is made with, whichever entry asks for it first.
	using folderModes = std::unordered_map<std::string, mode_t>;

	// The folder is there already. Folders without a mode of their own are made as mkdir does.
	explicit extractionFolders(const std::string& top, const folderModes& modes = {});
	~extractionFolders();
	extractionFolders(const extractionFolders&) = delete;
	extractionFolders& operator=(const extractionFolders&) = delete;

	// These answer a path that is good until the next call. A name is one of the archive, below the top folder.

	// The folder of that name, made with those above it when missing.
	std::string made(const std::string& name);
	// The same folder where it is there; '' when it or one above it is missing.
	std::string entered(const std::string& name);
	// Where an entry of that name goes, the folders above it made.
	std::string placeOf(const std::string& name);
	// Where the file of that name is; '' when a folder above it is missing.
	std::string standing(const std::string& name);

private:
	struct openFolder {
		std::string name;
		// -1 for one closed again, as a process may hold only so many open.
		int descriptor;
	};

	std::string top;
	folderModes modes;
	int topDescriptor;
	// Whether the system gives a path for a descriptor.
	bool goesByDescriptor = false;
	// From the top down.
	std::vector<openFolder> way;

	// False when one is missing that is not to be made.
	bool enter(const std::string& folder, bool makesMissing);
	void leaveBelow(std::size_t depth);
	int descriptorInUse() const;
	// The path of the folder in use as a reader knows it.
	std::string shownWay() const;
	// Opens the folder in the one in use; -1 when it is missing.
	int opened(const std::string& name, bool makesMissing) const;
	// What a folder of that name in the one in use is made with.
	mode_t modeToMake(const std::string& name) const;
	std::string pathInUse() const;
};
