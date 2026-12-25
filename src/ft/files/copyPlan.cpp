#include "copyPlan.h"

#include "accessList.h"
#include "fail.h"
#include "files.h"
#include "linkChain.h"
#include "pathKind.h"
#include "replacedFile.h"
#include "replacementFile.h"
#include "shownPath.h"
#include "unreadableFolder.h"

#include <fcntl.h>
#include <unistd.h>

namespace {
	const std::string LIST = "access control list";

	// The source's owner and group on the copy, or the group alone where this user may do no more. A refusal is no
	// error: modeFor() goes by the owner the copy has.
	void keepOwner(const struct stat& source, const std::string& to) {
		const uid_t unchanged = static_cast<uid_t>(-1);
		[[maybe_unused]] const bool isGiven = ::lchown(to.c_str(), source.st_uid, source.st_gid) == 0
			|| ::lchown(to.c_str(), unchanged, source.st_gid) == 0;
	}

	// The source's times on the copy, as cp -a keeps them. Measured: copies dated the moment they were made
	// put every file in a before-and-after comparison at a new time, so time no longer told which ones changed.
	// A filesystem that keeps no times is no reason to refuse the copy.
	void keepTimes(const struct stat& source, const std::string& to) {
		const struct timespec times[2] = {source.st_atim, source.st_mtim};
		::utimensat(AT_FDCWD, to.c_str(), times, AT_SYMLINK_NOFOLLOW);
	}

	// The source's mode for a copy, less a setuid or setgid bit that would serve another owner or group.
	mode_t modeFor(const struct stat& source, const std::string& copy) {
		mode_t mode = pathKind::modeOf(source);
		const std::optional<struct stat> own = files::linkStatus(copy);
		if(!own || own->st_uid != source.st_uid) mode &= ~static_cast<mode_t>(S_ISUID);
		if(!own || own->st_gid != source.st_gid) mode &= ~static_cast<mode_t>(S_ISGID);
		return mode;
	}

	// What is lacking is the "mode", or the "access control list", without which the mode would let in others than the
	// source does.
	[[noreturn]] void refuseUnlike(const std::string& source, const std::string& copy, const std::string& lacking) {
		const std::string reason = files::lastProblem();
		fail("stopped at " + shownPath::of(copy) + ", which cannot have the " + lacking + " of " + shownPath::of(source)
			+ ": " + reason + "; " + shownPath::of(source) + " is still there");
	}

	void keepMode(const struct stat& status, const std::string& source, const std::string& copy) {
		if(!files::setMode(copy, modeFor(status, copy))) refuseUnlike(source, copy, "mode");
	}

	// Whether a source is the file at the destination under another name, or a link that leads through it.
	bool leadsTo(const std::string& source, const std::string& destination) {
		const std::optional<struct stat> there = files::linkStatus(destination);
		if(!there) return false;
		for(const std::string& place : linkChain::of(source).places()) {
			const std::optional<struct stat> found = files::linkStatus(place);
			if(found && found->st_ino == there->st_ino && found->st_dev == there->st_dev) return true;
		}
		return false;
	}
}

copyPlan copyPlan::of(const plannedTree& tree, const placedPath& source, const placedPath& destination) {
	copyPlan plan;
	openFolders way;
	plan.add(tree, source, destination, way);
	while(way.next()) {
		const copiedFolder& folder = way.folder();
		plan.add(tree, folder.source.entry(way.entry()), folder.destination.entry(way.entry()), way);
	}
	return plan;
}

void copyPlan::refuseUncopyable() const {
	if(!closed.empty()) fail("cannot read the folder " + unreadableFolder::listed(closed) + "; nothing was changed");
	if(special.empty()) return;
	fail("cannot copy " + special + ": only files, folders and symlinks are copied; nothing was changed");
}

// Folders take their modes and times last, so a read-only folder still receives its files first and the
// files written into a folder do not move its modified time on.
Strings copyPlan::run(standingFile standing) const {
	Strings handedOver;
	const std::size_t total = steps.size();
	for(std::size_t done = 0; done < total; done++) {
		if(isApplied(steps[done], standing, handedOver)) continue;
		const std::string reason = files::lastProblem();
		fail("stopped at " + shownPath::of(steps[done].to) + " after " + std::to_string(done)
			+ " of " + std::to_string(total) + " items: " + reason);
	}
	for(auto made = steps.rbegin(); made != steps.rend(); made++) {
		if(made->kind != item::folder || made->exists) continue;
		const std::optional<struct stat> source = files::status(made->from);
		if(!source) continue;
		if(!accessList::copyWhereGiven(made->from, made->to)) refuseUnlike(made->from, made->to, LIST);
		keepMode(*source, made->from, made->to);
		keepTimes(*source, made->to);
	}
	return handedOver;
}

// The mode is set again after the owner, whose change takes setuid and setgid off.
void copyPlan::keepAccess() const {
	for(const step& step : steps) {
		const std::optional<struct stat> source = files::linkStatus(step.from);
		if(step.exists || !source) continue;
		keepOwner(*source, step.to);
		if(step.kind == item::link) continue;
		if(!accessList::copy(step.from, step.to)) refuseUnlike(step.from, step.to, LIST);
		keepMode(*source, step.from, step.to);
	}
}

void copyPlan::add(const plannedTree& tree, const placedPath& source, const placedPath& destination, openFolders& way) {
	if(tree.isFolder(source.place)) {
		addFolder(tree, source, destination, way);
	} else {
		addLeaf(tree, source, destination);
	}
}

void copyPlan::addFolder(const plannedTree& tree, const placedPath& source, const placedPath& destination,
	openFolders& way) {
	const bool exists = tree.isFolder(destination.place);
	if(!exists && tree.isOccupied(destination.place)) {
		fail("cannot put the folder " + shownPath::of(source.path) + "/ where the file "
			+ shownPath::of(destination.path) + " is");
	}
	carried.countFolder();
	steps.push_back({item::folder, source.path, destination.path, exists});
	const std::optional<Strings> names = tree.namesIn(source.place);
	if(!names) closed.push_back(source.path);
	way.enter({source, destination}, names.value_or(Strings()));
}

void copyPlan::addLeaf(const plannedTree& tree, const placedPath& source, const placedPath& destination) {
	if(tree.isFolder(destination.place)) {
		fail("cannot replace the folder " + shownPath::of(destination.path) + "/ with the file "
			+ shownPath::of(source.path));
	}
	if(tree.isOccupied(destination.place)) meetOccupant(tree, source, destination);
	const std::optional<struct stat> status = tree.statusOf(source.place);
	if(status && pathKind::isLink(*status)) {
		carried.countLink();
		steps.push_back({item::link, source.path, destination.path});
		return;
	}
	if(special.empty() && status && !pathKind::isFile(*status)) {
		special = shownPath::of(source.path) + ", " + pathKind::phrase(*status);
	}
	long long size = 0;
	if(status) size = static_cast<long long>(status->st_size);
	carried.countFile(size);
	steps.push_back({item::file, source.path, destination.path});
}

void copyPlan::meetOccupant(const plannedTree& tree, const placedPath& source, const placedPath& destination) {
	const std::string occupant = tree.originOf(destination.place);
	if(leadsTo(tree.originOf(source.place), occupant)) {
		fail(shownPath::of(source.path) + " and " + shownPath::of(destination.path)
			+ " are the same file; nothing was changed");
	}
	if(occupant == destination.place) {
		replacedFiles.push_back(destination.path);
	} else {
		onMoved.push_back({source.path, destination.path, occupant});
	}
}

// False when the filesystem refused it.
bool copyPlan::isApplied(const step& step, standingFile standing, Strings& handedOver) {
	if(step.kind == item::folder) return step.exists || files::makeFolder(step.to, 0700);
	return isCopied(step, standing, handedOver);
}

// What is there is replaced once the copy is whole, and a symlink is replaced rather than written through.
bool copyPlan::isCopied(const step& step, standingFile standing, Strings& handedOver) {
	const std::optional<struct stat> source = files::linkStatus(step.from);
	replacementFile copy(step.to, standing);
	if(!source || copy.path().empty()) return false;
	if(step.kind == item::link) {
		const std::optional<std::string> target = files::linkTarget(step.from);
		if(!target || !copy.installLink(*target)) return false;
		keepTimes(*source, step.to);
		return true;
	}
	if(!copy.copyFrom(step.from)) return false;
	keepTimes(*source, copy.path());
	const replacedFile old(step.to);
	if(!old.exists()) {
		return accessList::copyWhereGiven(step.from, copy.path()) && copy.install(modeFor(*source, copy.path()));
	}
	if(!old.giveWayTo(copy, old.mode())) return false;
	if(!old.ownerNote().empty()) handedOver.push_back(step.to);
	return true;
}
