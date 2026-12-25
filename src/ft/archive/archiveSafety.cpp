#include "archiveSafety.h"

#include "regex.h"
#include "wording.h"

#include <climits>

namespace {
	const std::string SEPARATORS = "~[/\\\\]~";
	const std::string ABSOLUTE = "~^([A-Za-z]:)?[/\\\\]~";
	// PATH_MAX counts the NUL at the end.
	constexpr long long LONGEST_TARGET = PATH_MAX - 1;

	// Whether a walk along the segments, from a folder this deep, never climbs over the top one.
	bool staysInside(long long depth, const Strings& segments) {
		for(const std::string& segment : segments) {
			if(segment.empty() || segment == ".") continue;
			if(segment == "..") {
				depth--;
			} else {
				depth++;
			}
			if(depth < 0) return false;
		}
		return true;
	}

	// The folder a name is in, as a text with a / after each segment: '' for the top one.
	std::string folderAround(const std::string& name) {
		return name.substr(0, name.rfind('/') + 1);
	}

	void step(std::string& folder, const std::string& segment) {
		if(segment != "..") {
			folder += segment + "/";
		} else if(!folder.empty()) {
			folder.pop_back();
			folder.resize(folder.rfind('/') + 1);
		}
	}

	bool holdsNul(const std::string& name) {
		return name.find('\0') != text::npos;
	}

	std::string nameOfFolder(std::string folder) {
		if(!folder.empty()) folder.pop_back();
		return folder;
	}
}

bool archivePath::isAbsolute(const std::string& name) {
	return regex::matches(ABSOLUTE, name);
}

bool archivePath::climbs(const std::string& name) {
	return text::isOneOf("..", regex::split(SEPARATORS, name));
}

std::string archivePath::linkOnTheWay(const std::string& name, const std::string& target, folderTrail& trail) {
	for(const std::string& folder : text::split("/", folderAround(name))) {
		if(!folder.empty()) trail.enter(folder);
	}
	for(const std::string& segment : text::split("/", target)) {
		if(segment.empty() || segment == ".") continue;
		if(trail.isAtLink()) return trail.path();
		if(segment != "..") {
			trail.enter(segment);
		} else if(!trail.path().empty()) {
			trail.leave();
		}
	}
	return "";
}

// A backslash separates on Windows alone, so the target has to stay inside read either way.
bool archivePath::linkStaysInside(const std::string& name, const std::string& target) {
	if(isAbsolute(target)) return false;
	const long long depth = text::countOf(name, "/");
	return staysInside(depth, text::split("/", target)) && staysInside(depth, regex::split(SEPARATORS, target));
}

std::string archivePath::linkDestination(const std::string& name, const std::string& target) {
	std::string folder = folderAround(name);
	for(const std::string& segment : regex::split(SEPARATORS, target)) {
		if(!segment.empty() && segment != ".") step(folder, segment);
	}
	return nameOfFolder(folder);
}

archiveSafety::archiveSafety(const archiveEntries& entries) {
	for(const archiveEntry& entry : entries) {
		if(entry.type == archiveEntry::kind::link) links.insert(entry.name);
		if(entry.holdsBytes()) {
			files.insert(entry.name);
		} else {
			files.erase(entry.name);
		}
	}
}

std::string archiveSafety::nameReason(const std::string& name) const {
	if(holdsNul(name)) return "a NUL byte in its name";
	if(archivePath::isAbsolute(name)) return "an absolute path";
	if(archivePath::climbs(name)) return "a .. segment";
	const std::string above = links.firstAbove(name);
	if(!above.empty()) return "inside " + above + ", a link the archive makes";
	const std::string file = files.firstAbove(name);
	if(!file.empty()) return "inside " + file + ", a file the archive makes";
	return "";
}

std::string archiveSafety::linkReason(const archiveEntry& entry) {
	const bool isLink = entry.type == archiveEntry::kind::link;
	if(!isLink && entry.type != archiveEntry::kind::hardlink) return "";
	std::string words = "a hard link";
	if(isLink) words = "a link";
	if(!entry.targetProblem.empty()) return words + " whose target cannot be read: " + entry.targetProblem;
	if(entry.name.empty()) return words + " in place of the folder extracted into";
	if(holdsNul(entry.target)) return words + " to a target with a NUL byte";
	if(!isLink) return "";
	if(entry.target.empty()) return "a link to nothing";
	if(std::ssize(entry.target) <= LONGEST_TARGET) return "";
	return "a link to a target of " + quantity::readable(std::ssize(entry.target), "byte", "bytes")
		+ ", more than the system takes";
}

std::string archiveSafety::reason(const archiveEntry& entry, const std::string& outside) const {
	const std::string& name = entry.name;
	const std::string& target = entry.target;
	std::string own = nameReason(name);
	if(own.empty()) own = linkReason(entry);
	if(!own.empty()) return own;
	std::string passed;
	std::string words = "a link to " + target;
	if(entry.type == archiveEntry::kind::link) {
		if(!archivePath::linkStaysInside(name, target)) return words + ", " + outside;
		nameSet::trail trail(links);
		passed = archivePath::linkOnTheWay(name, target, trail);
	} else if(entry.type == archiveEntry::kind::hardlink) {
		words = "a hard link to " + target;
		if(archivePath::isAbsolute(target) || archivePath::climbs(target)) return words + ", " + outside;
		passed = links.firstAbove(entry.linkedName());
	}
	if(passed.empty()) return "";
	return words + ", through " + passed + ", a link the archive makes";
}

orderedMap<std::string, std::string> archiveSafety::refusals(const archiveEntries& entries) {
	const archiveSafety safety(entries);
	orderedMap<std::string, std::string> refused;
	for(const archiveEntry& entry : entries) {
		const std::string why = safety.reason(entry, "outside the folder extracted into");
		if(!why.empty()) refused[entry.name] = why;
	}
	return refused;
}
