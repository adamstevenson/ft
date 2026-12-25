#pragma once
#include "descent.h"
#include "freePlace.h"
#include "plannedTree.h"
#include "text.h"
#include "transferTally.h"

#include <string>
#include <vector>

// Everything one copy does, worked out before any of it happens: the folders to create, the files
// and symlinks to copy, and the files they replace. A file landing on a folder, a folder on a file, or a
// file on itself under another name is refused here, before anything changes.
class copyPlan {
public:
	// The tree is as the transfers before this one leave it.
	static copyPlan of(const plannedTree& tree, const placedPath& source, const placedPath& destination);

	// A file or link that lands on one a transfer before this one will have put there, and that one's path now.
	struct landing {
		std::string from;
		std::string to;
		std::string occupant;
	};

	// The existing files it writes over.
	const Strings& replaced() const { return replacedFiles; }
	const std::vector<landing>& landingsOnMoved() const { return onMoved; }
	const transferTally& tally() const { return carried; }
	// The source's folders that cannot be read, so that the tally lacks what they hold.
	const Strings& closedFolders() const { return closed; }
	// Whether the source is a folder whose destination folder already exists.
	bool mergesIntoFolder() const { return steps[0].kind == item::folder && steps[0].exists; }
	// Refuses a folder that cannot be read, and a named pipe, socket or device: it has no content to copy, and
	// reading one waits for a writer.
	void refuseUncopyable() const;
	// A copy in a new place has the mode and the access control list of its source, and belongs to this user. One that
	// replaces a file has the mode, the list, the owner and the group of that file. Answers the replaced files that have
	// another owner or group now, as this user may not give a file away.
	Strings run(standingFile standing) const;
	// Gives what run() made the modes and lists of the sources, and their owners and groups as far as this user may.
	void keepAccess() const;

private:
	enum class item { folder, file, link };

	struct step {
		item kind;
		std::string from;
		std::string to;
		// Of a folder: it is there already, so it is left as it is.
		bool exists = false;
	};

	struct copiedFolder {
		placedPath source;
		placedPath destination;
	};
	using openFolders = descent<copiedFolder, std::string>;

	std::vector<step> steps;
	Strings replacedFiles;
	std::vector<landing> onMoved;
	Strings closed;
	// The first that is no file, folder or symlink, in words; '' for none.
	std::string special;
	transferTally carried;

	void add(const plannedTree& tree, const placedPath& source, const placedPath& destination, openFolders& way);
	// What it holds comes next on the way.
	void addFolder(const plannedTree& tree, const placedPath& source, const placedPath& destination, openFolders& way);
	void addLeaf(const plannedTree& tree, const placedPath& source, const placedPath& destination);
	// Weighs what a file or link lands on.
	void meetOccupant(const plannedTree& tree, const placedPath& source, const placedPath& destination);
	// These add a replaced file that has another owner now to the list.
	static bool isApplied(const step& step, standingFile standing, Strings& handedOver);
	static bool isCopied(const step& step, standingFile standing, Strings& handedOver);
};
