#pragma once
#include "leftNames.h"
#include "text.h"

#include <string>
#include <utility>
#include <vector>

// The names a batch puts others in place of, file by file, and where the old ones still stand beyond the file that got
// the new one. Measured: a setting renamed in three files was left at its reader in a fourth that the same batch wrote,
// and a call in a file the batch had not touched; told of neither, the models reported every use renamed.
class renamesAcross {
public:
	// An old name that a file still has, renamed in others.
	struct leftover {
		std::string name;
		std::string newName;
		Strings renamedIn;
		Strings lines;

		// What to say of it once these files are written, '' when none of those that renamed it is.
		std::string words(const Strings& written) const;
	};

	void add(const std::string& path, const leftNames& names) { files.emplace_back(path, names); }
	// Those of one file, whose own renamings leftNames tells of.
	std::vector<leftover> leftIn(const std::string& path, const std::string& original, const std::string& updated) const;
	// For each name renamed alike in several written files, the files below the caller's folder, or below the one the
	// written files share, that still have it and are not in the batch. '' stands for a look that was not finished in time
	// as for one that found nothing: half a list would be taken for all of it.
	Strings elsewhere(const Strings& written) const;

private:
	std::vector<std::pair<std::string, leftNames>> files;

	// The old and the new name of each renaming that several of these files share.
	std::vector<std::pair<std::string, std::string>> sharedBy(const Strings& written) const;
	bool isTraded(const std::string& name) const;
};
