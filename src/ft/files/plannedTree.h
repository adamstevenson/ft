#pragma once
#include "text.h"

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <sys/stat.h>
#include <unordered_map>

// A path as a call names it, and the place it leads to in a plannedTree.
struct placedPath {
	std::string path;
	std::string place;

	placedPath entry(const std::string& name) const { return {path + "/" + name, place + "/" + name}; }
};

// The folder tree as the transfers planned so far will leave it, worked out without a change on the disk. A place is
// an absolute path with no link among its folders, as placeOf() gives it.
class plannedTree {
public:
	// Where a path will lead: every linked folder on the way followed, a link at its end not.
	std::string placeOf(const std::string& path) const { return walked(path, false); }
	// The same with a link at its end followed too.
	std::string endOf(const std::string& path) const { return walked(path, true); }

	// The path that holds now what will stand at the place; '' for nothing, and for a folder the plan makes.
	std::string originOf(const std::string& place) const { return at(place).origin; }
	std::optional<struct stat> statusOf(const std::string& place) const;
	bool isOccupied(const std::string& place) const;
	// A real folder, not a link to one.
	bool isFolder(const std::string& place) const;
	// What a folder will hold, in byte order; nothing for one that cannot be read or entered.
	std::optional<Strings> namesIn(const std::string& folder) const;
	// The nearest folder above the place that is on the disk now and that no transfer touches.
	std::string lastingFolderAbove(const std::string& place) const;

	// Makes the missing folders above it too.
	void makeFolder(const std::string& place);
	// A folder copied onto a folder is merged into it.
	void copy(const std::string& from, const std::string& to);
	void remove(const std::string& place);

private:
	struct occupant {
		std::string origin;
		bool isMadeFolder = false;

		bool isNothing() const { return origin.empty() && !isMadeFolder; }
	};
	using occupants = std::map<std::string, occupant, std::less<>>;

	// The places that will hold something other than now. What lies in one of them comes with it.
	occupants changes;
	// The target of each path a walk has asked for, nothing for one that is no link. The disk stays as it is while a call
	// is planned.
	mutable std::unordered_map<std::string, std::optional<std::string>> targets;

	std::string walked(const std::string& path, bool followsLast) const;
	const std::optional<std::string>& targetOf(const std::string& origin) const;
	occupant at(const std::string& place) const;
	// A copy that replaces what is there, a folder whole.
	void placeCopy(const std::string& from, const std::string& to);
	// The changes in a folder at any depth, by their path from the folder.
	occupants changesIn(const std::string& folder) const;
	void forgetChangesIn(const std::string& folder);
};
