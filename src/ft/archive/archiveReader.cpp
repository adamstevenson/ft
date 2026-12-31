#include "archiveReader.h"

#include "fail.h"
#include "fileAttributes.h"
#include "pathKind.h"
#include "wording.h"

namespace {
	constexpr int FOLDER_MODE = 0755;
	constexpr int FILE_MODE = 0644;
	// Four times the longest path of Linux. The folders above every entry are looked at one by one, and those of a name
	// without a limit would take hours and all memory.
	constexpr long long LONGEST_NAME = 16384;
	// In the order of archiveEntry::kind.
	constexpr std::string_view TYPE_LETTERS = "-dlh?";

	int defaultMode(archiveEntry::kind type) {
		if(type == archiveEntry::kind::folder) return FOLDER_MODE;
		return FILE_MODE;
	}

	void refuseTooLong(const std::string& name, const std::string& what) {
		if(std::ssize(name) <= LONGEST_NAME) return;
		fail("the archive holds " + what + " of " + quantity::readable(std::ssize(name), "byte", "bytes")
			+ ", and ft reads names of at most " + quantity::readable(LONGEST_NAME, "byte", "bytes"));
	}

	// The index of the next file from there on, the number of entries when there is none.
	std::size_t nextFile(const archiveEntries& entries, std::size_t index) {
		while(index < entries.size() && entries[index].type != archiveEntry::kind::file) index++;
		return index;
	}

	void requireUnchanged(bool isUnchanged) {
		if(!isUnchanged) fail("the archive changed while it was read");
	}
}

archiveEntry archiveEntry::make(const std::string& name, kind type, long long size, long long mode, long long mtime,
	const std::string& target) {
	archiveEntry entry;
	entry.name = tidy(name);
	entry.type = type;
	entry.size = size;
	if(mode >= 0) entry.recordedMode = static_cast<int>(mode & pathKind::MODE_BITS);
	entry.mode = entry.recordedMode.value_or(defaultMode(type)) & 0777;
	entry.mtime = mtime;
	entry.target = target;
	return entry;
}

void archiveEntry::requireReadableNames() const {
	refuseTooLong(name, "a name");
	refuseTooLong(target, "a link target");
}

std::string archiveEntry::modeText() const {
	return TYPE_LETTERS[static_cast<std::size_t>(type)] + fileAttributes::permissions(static_cast<mode_t>(mode));
}

std::string archiveEntry::listedName() const {
	if(type == kind::folder) return name + "/";
	return name;
}

transferTally archiveEntry::tally(const archiveEntries& entries) {
	transferTally tally;
	for(const archiveEntry& entry : entries) {
		if(entry.holdsBytes()) tally.countFile(entry.size);
		if(entry.type == kind::link) tally.countLink();
		if(entry.type == kind::folder) tally.countFolder();
	}
	return tally;
}

std::string archiveEntry::tidy(const std::string& name) {
	Strings kept;
	for(const std::string& segment : text::split("/", name)) {
		if(!segment.empty() && segment != ".") kept.push_back(segment);
	}
	const std::string tidied = text::join("/", kept);
	if(text::startsWith(name, "/")) return "/" + tidied;
	return tidied;
}

void archiveReader::eachFileOf(const archiveEntries& known, const indexVisitor& visit) {
	std::size_t index = nextFile(known, 0);
	eachFile([&](const archiveEntry& entry, byteStream& content) {
		requireUnchanged(index < known.size() && entry.name == known[index].name && entry.size == known[index].size);
		visit(index, content);
		index = nextFile(known, index + 1);
	});
	requireUnchanged(index == known.size());
}
