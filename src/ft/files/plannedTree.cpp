#include "plannedTree.h"

#include "descent.h"
#include "files.h"
#include "fileTree.h"
#include "linkChain.h"
#include "pathKind.h"
#include "unreadableFolder.h"

#include <algorithm>
#include <set>

namespace {
	// The parts of a path, the last one first, so that the next to walk is at the end.
	Strings partsAhead(const std::string& path) {
		Strings parts = text::split("/", path);
		std::reverse(parts.begin(), parts.end());
		return parts;
	}
}

std::string plannedTree::walked(const std::string& path, bool followsLast) const {
	Strings ahead = partsAhead(path);
	if(!text::startsWith(path, "/")) {
		const Strings working = partsAhead(files::currentFolder());
		ahead.insert(ahead.end(), working.begin(), working.end());
	}
	std::string place;
	std::size_t linksLeft = linkChain::MOST_LINKS;
	while(!ahead.empty()) {
		const std::string part = ahead.back();
		ahead.pop_back();
		if(part.empty() || part == ".") continue;
		if(part == "..") {
			place = place.substr(0, place.rfind('/'));
			continue;
		}
		const std::string next = place + "/" + part;
		std::optional<std::string> target;
		if((followsLast || !ahead.empty()) && linksLeft > 0) target = targetOf(originOf(next));
		if(!target) {
			place = next;
			continue;
		}
		linksLeft--;
		if(text::startsWith(*target, "/")) place.clear();
		const Strings targetParts = partsAhead(*target);
		ahead.insert(ahead.end(), targetParts.begin(), targetParts.end());
	}
	if(place.empty()) return "/";
	return place;
}

const std::optional<std::string>& plannedTree::targetOf(const std::string& origin) const {
	const auto [found, isNew] = targets.try_emplace(origin);
	if(isNew) found->second = files::linkTarget(origin);
	return found->second;
}

plannedTree::occupant plannedTree::at(const std::string& place) const {
	if(changes.empty()) return {place};
	// The place and each folder above it, as a view, since a job of thousands of files asks this for every one.
	std::string_view above = place;
	while(!above.empty()) {
		const auto change = changes.find(above);
		if(change != changes.end()) {
			if(above == place) return change->second;
			if(change->second.origin.empty()) return {};
			return {change->second.origin + place.substr(above.size())};
		}
		above = above.substr(0, above.rfind('/'));
	}
	return {place};
}

std::optional<struct stat> plannedTree::statusOf(const std::string& place) const {
	return files::linkStatus(originOf(place));
}

bool plannedTree::isOccupied(const std::string& place) const {
	const occupant found = at(place);
	return found.isMadeFolder || fileTree::occupied(found.origin);
}

bool plannedTree::isFolder(const std::string& place) const {
	const occupant found = at(place);
	return found.isMadeFolder || fileTree::isFolder(found.origin);
}

std::optional<Strings> plannedTree::namesIn(const std::string& folder) const {
	std::optional<Strings> listed = Strings();
	const std::string origin = originOf(folder);
	if(!origin.empty()) {
		listed = files::names(origin);
		if(!listed || !unreadableFolder::canEnter(origin)) return std::nullopt;
	}
	const occupants changed = changesIn(folder);
	if(changed.empty()) return listed;
	std::set<std::string> names(listed->begin(), listed->end());
	for(const auto& [name, found] : changed) {
		if(text::contains(name, "/")) continue;
		if(found.isNothing()) {
			names.erase(name);
		} else {
			names.insert(name);
		}
	}
	return Strings(names.begin(), names.end());
}

std::string plannedTree::lastingFolderAbove(const std::string& place) const {
	std::string folder = files::folderOf(place);
	while(originOf(folder) != folder || !fileTree::occupied(folder)) folder = files::folderOf(folder);
	return folder;
}

void plannedTree::makeFolder(const std::string& place) {
	Strings missing;
	for(std::string folder = place; !isOccupied(folder); folder = files::folderOf(folder)) missing.push_back(folder);
	for(const std::string& folder : missing) changes[folder] = {"", true};
}

void plannedTree::copy(const std::string& from, const std::string& to) {
	if(!isFolder(from) || !isFolder(to)) {
		placeCopy(from, to);
		return;
	}
	struct mergedFolder {
		std::string from;
		std::string to;
	};
	descent<mergedFolder, std::string> way;
	way.enter({from, to}, namesIn(from).value_or(Strings()));
	while(way.next()) {
		const mergedFolder entry = {way.folder().from + "/" + way.entry(), way.folder().to + "/" + way.entry()};
		if(isFolder(entry.from) && isFolder(entry.to)) {
			way.enter(entry, namesIn(entry.from).value_or(Strings()));
		} else {
			placeCopy(entry.from, entry.to);
		}
	}
}

void plannedTree::placeCopy(const std::string& from, const std::string& to) {
	const occupant copied = at(from);
	const occupants held = changesIn(from);
	forgetChangesIn(to);
	changes[to] = copied;
	for(const auto& [name, found] : held) changes[to + "/" + name] = found;
}

void plannedTree::remove(const std::string& place) {
	forgetChangesIn(place);
	changes[place] = {};
}

plannedTree::occupants plannedTree::changesIn(const std::string& folder) const {
	const std::string prefix = folder + "/";
	occupants found;
	for(auto change = changes.lower_bound(prefix); change != changes.end(); ++change) {
		if(!text::startsWith(change->first, prefix)) break;
		found[change->first.substr(prefix.size())] = change->second;
	}
	return found;
}

void plannedTree::forgetChangesIn(const std::string& folder) {
	const std::string prefix = folder + "/";
	auto change = changes.lower_bound(prefix);
	while(change != changes.end() && text::startsWith(change->first, prefix)) change = changes.erase(change);
}
