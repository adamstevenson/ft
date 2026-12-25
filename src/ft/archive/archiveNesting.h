#pragma once
#include "archiveReader.h"
#include "temporaryFile.h"

#include <memory>
#include <optional>
#include <string>

// An archive, or one inside it reached by name: the member "in.tar.gz/docs/a.txt" of a.zip opens a.zip, then
// in.tar.gz inside it. An inner archive is copied to a private temp file for as long as it or one inside it is being
// read; nothing is extracted.
class archiveNesting {
public:
	// Between an archive and the one inside it, where the two are shown.
	static constexpr const char* INSIDE = " → ";

	archiveNesting(const std::string& archive, const std::string& member);

	const archiveEntries& entries() const { return held; }
	// "a.zip", or "a.zip → in.tar.gz" for an archive inside it.
	const std::string& shown() const { return names; }
	// "2048 bytes on disk", or "1024 bytes packed" for an archive inside another.
	const std::string& sizeWords() const { return size; }
	// What the member names below the innermost archive reached; '' when it names that archive.
	const std::string& rest() const { return below; }
	// The last of that name, which is the one text() reads.
	std::optional<archiveEntry> fileEntry(const std::string& name) const;
	// The one file an archive holds, as a .gz does; '' when it holds none or several.
	std::string onlyFile() const;
	// The parameter that names an entry of the innermost archive from the outer one: member="in.tar.gz/docs/a.txt".
	std::string memberCall(const std::string& name) const;
	// The call that lists the innermost archive: action="list" member="in.tar.gz".
	std::string listCall() const;
	// "; it holds member="pkg/docs/a.txt"": the members that end in the path the rest names, else those of its file
	// name; '' for none.
	std::string nearMisses() const;
	// " (the one entry found for docs/a.txt)" when the member was given by the end of its name, else ''.
	std::string foundByWords() const;
	// The first most bytes of the file entry of that name.
	std::string text(const std::string& name, std::size_t most) const;

private:
	// The innermost archive reached, when that is one inside another.
	std::unique_ptr<temporaryFile> copy;
	std::unique_ptr<archiveReader> reader;
	archiveEntries held;
	std::string names;
	std::string size;
	std::string asked;
	std::string below;
	// The inner archives gone through, each with a / after it.
	std::string through;
	bool isCompleted = false;

	// Whether an entry has the name, or lies below it.
	bool holds(const std::string& name) const;
	// The files whose name ends in the path, or that lead to it as an archive, by the member that names each.
	Strings entriesEndingIn(const std::string& path) const;
	void completeName();
	std::string innerName() const;
	void descend(const std::string& name);
	std::unique_ptr<temporaryFile> copyOf(const std::string& name) const;
};
