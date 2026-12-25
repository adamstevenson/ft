#include "hashInputs.h"

#include "files.h"
#include "fileTree.h"
#include "givenFiles.h"
#include "pathGlob.h"
#include "pathKind.h"
#include "shownPath.h"
#include "wording.h"

#include <cerrno>
#include <unordered_set>

namespace {
	// A file in a folder one may not enter may well exist.
	std::string absenceOf(const std::string& path) {
		const bool isThere = files::linkStatus(path).has_value();
		if(!isThere && errno == EACCES) return "no access to its folder";
		return "no such file";
	}
}

void hashInputs::gather(const Strings& given) {
	const Strings paths = givenFiles::expandInto(given, globCaseMisses, selection.excludes());
	for(const std::string& path : paths) {
		if(!fileTree::occupied(path)) {
			absent[path] = absenceOf(path);
		} else if(fileTree::isFolder(path)) {
			selection.walk().entries(path, [this](const walkedEntry& entry) { addSelected(entry); });
		} else {
			addSelected(walkedEntry(path));
		}
	}
	// One walk meets each path once; paths given beside each other can overlap.
	if(paths.size() > 1) dropRepeats();
}

void hashInputs::dropRepeats() {
	std::unordered_set<std::string> met;
	std::erase_if(found, [&](const hashInput& input) { return !met.insert(input.path).second; });
}

void hashInputs::addSelected(const walkedEntry& entry) {
	if(!selection.accepts(entry)) return;
	const std::string& path = entry.path();
	if(entry.isFile()) return addFile(path, false, entry.status());
	if(entry.isFolder()) return;
	if(!entry.isLink()) {
		otherKinds[path] = pathKind::word(entry.status());
		return;
	}
	if(follow) {
		const std::optional<struct stat> target = files::status(path);
		if(target && S_ISREG(target->st_mode)) return addFile(path, true, *target);
	}
	unhashedLinks[path] = linkChain::of(path);
}

void hashInputs::addFile(const std::string& path, bool isLink, const struct stat& status) {
	found.push_back({path, isLink, static_cast<long long>(status.st_size), status.st_dev, status.st_ino});
	if(found.size() > most) selection.walk().stop();
}

std::string hashInputs::otherKindsText() const {
	Strings shown;
	for(const auto& [path, kind] : otherKinds) shown.push_back(shownPath::of(path) + " (" + kind + ")");
	return briefList::of(shown);
}

std::string hashInputs::linksText() const {
	Strings shown;
	for(const auto& [path, chain] : unhashedLinks) {
		std::string words = shownPath::of(path);
		if(!chain.resolves()) words += " (" + chain.state() + ")";
		shown.push_back(words);
	}
	const long long count = static_cast<long long>(shown.size());
	const std::string listed = briefList::of(shown);
	if(follow) return quantity::of(count, "link that leads", "links that lead") + " to no file: " + listed;
	return quantity::of(count, "link", "links") + ": " + listed + "; follow=true hashes the files they lead to";
}

void hashInputs::writeCaseNotes() const {
	selection.writeCaseNote();
	globCaseMisses.writeNote(pathGlob::caseSelector(globCaseMisses));
}

std::string hashInputs::caseClauses() const {
	return selection.caseClause() + globCaseMisses.clause(pathGlob::caseSelector(globCaseMisses));
}
