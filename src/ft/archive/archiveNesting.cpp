#include "archiveNesting.h"

#include "archiveKind.h"
#include "fail.h"
#include "files.h"
#include "fullProgram.h"
#include "heldNames.h"
#include "shownPath.h"
#include "wording.h"

#include <ranges>

namespace {
	// The member as it should have been named, when the path asked for is the end of this one's name, or leads through
	// this one as an archive: pkg/in.tar.gz/a.txt for in.tar.gz/a.txt; else ''.
	std::string memberEndingIn(const std::string& name, const std::string& asked) {
		if(text::endsWith(name, "/" + asked)) return name;
		if(archiveKind::recognised(name).empty()) return "";
		const std::size_t length = name.size();
		for(std::size_t slash = asked.find('/'); slash < length; slash = asked.find('/', slash + 1)) {
			if(text::endsWith(name, "/" + asked.substr(0, slash))) return name + asked.substr(slash);
		}
		return "";
	}

	// Written straight into the file, which nobody else reads: a rename over it would have some filesystems write it to
	// the disk at once, for every one of thousands of nested archives.
	void writeInto(const std::string& path, byteStream& content, const std::string& name) {
		bool isWritten = files::write(path, "");
		for(std::string_view bytes = content.chunk(); isWritten && !bytes.empty(); bytes = content.chunk()) {
			isWritten = files::append(path, bytes);
		}
		const std::string shown = shownPath::onOneLine(name);
		if(!isWritten) fail("cannot write a temp file to read " + shown + ": " + files::lastProblem());
		if(!content.isSound()) fail("cannot read all of " + shown + ": " + files::lastProblem());
	}
}

archiveNesting::archiveNesting(const std::string& archive, const std::string& member)
	: reader(archiveKind::reader(archive)), held(reader->entries()), names(shownPath::of(archive)),
	size(byteSize::exactWithin(files::size(archive)) + " on disk"), asked(text::trim(member, "/")), below(asked) {
	completeName();
	for(std::string inner = innerName(); !inner.empty(); inner = innerName()) {
		descend(inner);
		completeName();
	}
}

// A member given by the end of its name is the one entry that ends so; where several do, or an entry has the very
// name, it stays as given.
void archiveNesting::completeName() {
	if(below.empty() || !innerName().empty() || holds(below)) return;
	const Strings ending = entriesEndingIn(below);
	if(ending.size() != 1) return;
	below = ending[0];
	isCompleted = true;
}

bool archiveNesting::holds(const std::string& name) const {
	heldNames inArchive;
	for(const archiveEntry& entry : held) inArchive.add(entry);
	return inArchive.contains(name);
}

std::optional<archiveEntry> archiveNesting::fileEntry(const std::string& name) const {
	for(const archiveEntry& entry : held | std::views::reverse) {
		if(entry.name == name && entry.type == archiveEntry::kind::file) return entry;
	}
	return std::nullopt;
}

std::string archiveNesting::onlyFile() const {
	std::string only;
	for(const archiveEntry& entry : held) {
		if(!entry.holdsBytes()) continue;
		if(!only.empty()) return "";
		only = entry.name;
	}
	return only;
}

std::string archiveNesting::memberCall(const std::string& name) const {
	return "member=\"" + through + name + "\"";
}

std::string archiveNesting::listCall() const {
	if(through.empty()) return "action=\"list\"";
	return "action=\"list\" member=\"" + text::trimRight(through, "/") + "\"";
}

Strings archiveNesting::entriesEndingIn(const std::string& path) const {
	Strings ending;
	for(const archiveEntry& entry : held) {
		if(entry.type != archiveEntry::kind::file) continue;
		const std::string whole = memberEndingIn(entry.name, path);
		if(!whole.empty()) ending.push_back(whole);
	}
	return ending;
}

std::string archiveNesting::nearMisses() const {
	Strings near = entriesEndingIn(below);
	if(near.empty()) {
		for(const archiveEntry& entry : held) {
			const bool isNamesake = files::nameOf(entry.name) == files::nameOf(below);
			if(isNamesake && entry.type == archiveEntry::kind::file) near.push_back(entry.name);
		}
	}
	if(near.empty()) return "";
	Strings calls;
	for(const std::string& name : near) calls.push_back(memberCall(name));
	return "; it holds " + briefList::of(calls);
}

std::string archiveNesting::foundByWords() const {
	if(!isCompleted) return "";
	return " (the one entry found for " + asked + ")";
}

std::string archiveNesting::text(const std::string& name, std::size_t most) const {
	std::string text;
	reader->eachFile([&](const archiveEntry& entry, byteStream& content) {
		if(entry.name == name) text = content.read(most);
	});
	return text;
}

// The longest file entry named like an archive that the rest of the member runs through, or ''.
std::string archiveNesting::innerName() const {
	std::string found;
	for(const archiveEntry& entry : held) {
		if(entry.type != archiveEntry::kind::file || archiveKind::recognised(entry.name).empty()) continue;
		const bool isThrough = below == entry.name || text::startsWith(below, entry.name + "/");
		if(isThrough && entry.name.size() > found.size()) found = entry.name;
	}
	return found;
}

void archiveNesting::descend(const std::string& name) {
	// Before the copy is made, as it runs the call again from its start.
	if(archiveKind::of(name) == archiveKind::ZIP) fullProgram::require();
	std::unique_ptr<temporaryFile> inner = copyOf(name);
	size = byteSize::exactWithin(files::size(inner->path())) + " packed";
	reader = archiveKind::readerOf(inner->path(), name);
	held = reader->entries();
	// The archive around it is read no more, so its own copy goes now.
	copy = std::move(inner);
	names += INSIDE + shownPath::onOneLine(name);
	through += name + "/";
	below = text::trimLeft(below.substr(name.size()), "/");
}

std::unique_ptr<temporaryFile> archiveNesting::copyOf(const std::string& name) const {
	auto copied = std::make_unique<temporaryFile>("ft-nested-");
	const std::string shown = shownPath::onOneLine(name) + " in " + names;
	if(copied->path().empty()) fail("cannot make a temp file to read " + shown + ": " + files::lastProblem());
	reader->eachFile([&](const archiveEntry& entry, byteStream& content) {
		if(entry.name == name) writeInto(copied->path(), content, shown);
	});
	return copied;
}
