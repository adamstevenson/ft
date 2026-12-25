#include "archiveListing.h"

#include "archiveKind.h"
#include "archiveSafety.h"
#include "decodedFile.h"
#include "fail.h"
#include "ftReport.h"
#include "heldNames.h"
#include "shownPath.h"
#include "wording.h"

#include <algorithm>
#include <span>

namespace {
	constexpr std::size_t MOST_BYTES = 67108864;

	const std::string COLUMNS = "  mode                size  name\n";
	const std::string ZIP_COLUMNS = "  mode         compressed method         size  name\n";
	constexpr const char* REFUSED_MARK = "!";

	using refusedNames = orderedMap<std::string, std::string>;

	std::string refusalNote(const refusedNames& refused) {
		Strings named;
		for(const auto& [name, reason] : refused) named.push_back(shownPath::onOneLine(name + " (" + reason + ")"));
		return "extract refuses " + briefList::of(named);
	}

	// "src/ (23 bytes), README (1024 bytes)": each first path segment with the bytes of the files under it.
	std::string topLevel(const archiveEntries& entries) {
		orderedMap<std::string, long long> bytes;
		for(const archiveEntry& entry : entries) {
			if(entry.name.empty()) continue;
			const std::size_t slash = entry.listedName().find('/');
			std::string top = entry.name;
			if(slash != text::npos) top = entry.listedName().substr(0, slash + 1);
			long long& held = bytes[top];
			if(entry.holdsBytes()) held += entry.size;
		}
		Strings parts;
		for(const auto& [top, size] : bytes) {
			parts.push_back(shownPath::onOneLine(top) + " (" + byteSize::exactWithin(size) + ")");
		}
		return briefList::of(parts);
	}

	// A zip entry's compressed bytes and method, "      312 deflate  "; '' for a tar, which packs as a whole.
	std::string packing(const archiveEntry& entry) {
		if(entry.method.empty()) return "";
		std::string packed = "-";
		if(entry.type == archiveEntry::kind::file) packed = std::to_string(entry.packed);
		return text::padLeft(packed, 9) + " " + text::padRight(entry.method, 9) + " ";
	}

	// " (not in the archive)" or " (outside the archive)" after a symlink whose target the archive does not hold, so a
	// link that will extract broken is seen before extracting; '' when it is held.
	std::string targetState(const archiveEntry& entry, const heldNames& held) {
		if(entry.type != archiveEntry::kind::link) return "";
		if(!archivePath::linkStaysInside(entry.name, entry.target)) return " (outside the archive)";
		if(held.contains(archivePath::linkDestination(entry.name, entry.target))) return "";
		return " (not in the archive)";
	}

	std::string rowOf(const archiveEntry& entry, const heldNames& held) {
		std::string size = "-";
		if(entry.type == archiveEntry::kind::file) size = std::to_string(entry.size);
		std::string text = entry.modeText() + " " + packing(entry) + text::padLeft(size, 9) + "  " + entry.listedName();
		if(!entry.target.empty()) text += " -> " + entry.target + targetState(entry, held);
		return shownPath::onOneLine(text) + "\n";
	}

	std::string verdictOf(const archiveNesting& nesting, std::size_t refusedCount) {
		std::string verdict = nesting.shown() + " holds " + archiveEntry::tally(nesting.entries()).label()
			+ " unpacked (" + nesting.sizeWords() + "); top level: " + topLevel(nesting.entries());
		if(refusedCount == 0) return verdict;
		return verdict + "; extract would refuse " + quantity::of(refusedCount, "entry", "entries") + " (marked "
			+ REFUSED_MARK + ") and write nothing";
	}

	// How the first archive inside this one is listed and read; '' when it holds none.
	std::string innerArchiveWords(const archiveNesting& nesting) {
		for(const archiveEntry& entry : nesting.entries()) {
			if(entry.type != archiveEntry::kind::file || archiveKind::recognised(entry.name).empty()) continue;
			return shownPath::onOneLine(entry.name) + " is an archive itself: "
				+ nesting.memberCall(entry.name) + " lists it, "
				+ nesting.memberCall(entry.name + "/<name>") + " reads a file in it";
		}
		return "";
	}

	// The first file that is no archive, '' for none.
	std::string firstFile(const archiveEntries& entries) {
		for(const archiveEntry& entry : entries) {
			if(entry.type == archiveEntry::kind::file && archiveKind::recognised(entry.name).empty()) return entry.name;
		}
		return "";
	}

	void showLines(const std::string& text, long long most) {
		const std::unique_ptr<byteStream> lines = byteStream::ofText(text);
		std::string_view line;
		for(long long number = 1; number <= most && lines->nextLine(line); number++) {
			if(line.ends_with('\n')) line.remove_suffix(1);
			const std::string data = std::string(line) + "\n";
			ftReport::row(std::to_string(number) + ":" + data, data);
		}
	}
}

int archiveMemberRead::report(const archiveNesting& nesting, long long lines) {
	std::string member = nesting.rest();
	if(member.empty()) member = nesting.onlyFile();
	const std::string& shown = nesting.shown();
	const std::optional<archiveEntry> entry = nesting.fileEntry(member);
	if(!entry) {
		std::string near = nesting.nearMisses();
		if(near.empty()) near = "; " + nesting.listCall() + " shows its names";
		fail(shown + " holds no file named " + member + near);
	}
	const std::string text = nesting.text(member, MOST_BYTES);
	if(decodedFile::looksBinary(text)) {
		ftReport::verdict(shownPath::onOneLine(member) + " in " + shown + " is binary ("
			+ byteSize::exactWithin(entry->size)
			+ "); extract it to work with it");
		return FT_OK;
	}
	const std::string size = byteSize::exact(entry->size);
	long long count = text::countOf(text, "\n");
	if(!text.empty() && text.back() != '\n') count++;
	ftReport::verdict(shownPath::onOneLine(member) + " in " + shown + ": " + size + ", "
		+ quantity::of(count, "line", "lines")
		+ ", read without extracting" + nesting.foundByWords());
	showLines(text, lines);
	if(count > lines) {
		ftReport::note(quantity::of(count - lines, "more line", "more lines") + "; pass limit to read more");
	}
	const long long length = static_cast<long long>(text.size());
	if(length < entry->size) ftReport::note("read the first " + byteSize::label(length) + " of " + size);
	return FT_OK;
}

int archiveListing::report(const archiveNesting& nesting, long long limit) {
	const archiveEntries& entries = nesting.entries();
	if(entries.empty()) return ftReport::noResult(nesting.shown() + " is empty");
	const refusedNames refused = archiveSafety::refusals(entries);
	ftReport::verdict(verdictOf(nesting, refused.size()));
	if(entries[0].method.empty()) {
		ftReport::label(COLUMNS);
	} else {
		ftReport::label(ZIP_COLUMNS);
	}
	heldNames held;
	for(const archiveEntry& entry : entries) held.add(entry);
	const long long count = static_cast<long long>(entries.size());
	for(const archiveEntry& entry : std::span(entries).first(static_cast<std::size_t>(std::min(count, limit)))) {
		std::string mark = " ";
		if(refused.has(entry.name)) mark = REFUSED_MARK;
		ftReport::row(mark + rowOf(entry, held), entry.listedName() + "\t" + std::to_string(entry.size) + "\n");
	}
	if(count > limit) {
		ftReport::note(quantity::of(count - limit, "more entry", "more entries") + "; pass limit to list more");
	}
	if(!refused.empty()) ftReport::note(refusalNote(refused));
	const std::string inner = innerArchiveWords(nesting);
	if(!inner.empty()) ftReport::note(inner);
	return FT_OK;
}

int archiveListing::reportForRead(const archiveNesting& nesting, long long limit) {
	const int exit = report(nesting, limit);
	const std::string file = firstFile(nesting.entries());
	if(file.empty()) return exit;
	ftReport::note("read was given no file in the archive, so this is its listing; " + nesting.memberCall(file)
		+ " reads one");
	return exit;
}
