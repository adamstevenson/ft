#include "hashManifestCheck.h"

#include "byteStream.h"
#include "callerFolder.h"
#include "digestCheck.h"
#include "fail.h"
#include "fileDigests.h"
#include "files.h"
#include "fileTree.h"
#include "ftReport.h"
#include "givenPath.h"
#include "pathKind.h"
#include "regex.h"
#include "shownPath.h"
#include "wording.h"

#include <algorithm>
#include <cerrno>
#include <optional>
#include <vector>

namespace {
	// "HASH  path" or "HASH *path" (the binary marker); a leading backslash means the path is escaped.
	const std::string GNU_LINE = "~^(\\\\?)([0-9a-fA-F]+) [ *](.+)$~";
	// "SHA256 (path) = HASH", as sha256sum --tag and BSD tools write it, a leading backslash as above.
	const std::string TAGGED_LINE = "~^(\\\\?)(MD5|SHA1|SHA256|SHA512) \\((.+)\\) = ([0-9a-fA-F]+)$~";
	const std::string ESCAPE = "~\\\\([\\\\nr])~";

	enum class outcome { OK, FAILED, MISSING };

	std::string wordOf(outcome state) {
		if(state == outcome::OK) return "OK";
		if(state == outcome::FAILED) return "FAILED";
		return "MISSING";
	}

	struct manifestEntry {
		// Where the file is, and the path as the line writes it.
		std::string path;
		std::string written;
		std::string digest;
		std::string algorithm;
		outcome state = outcome::MISSING;
		// "cannot be read: Permission denied" or "it is a folder", '' for a file that was read or is not there.
		std::string problem;
	};

	std::string unescaped(const std::string& path) {
		return regex::replaceEach(ESCAPE, [](const regex::match& found) {
			if(found[1] == "n") return std::string("\n");
			if(found[1] == "r") return std::string("\r");
			return found[1];
		}, path);
	}

	// mark is the backslash before an escaped path, or ''.
	manifestEntry entryOf(const std::string& mark, const std::string& written, const std::string& digest,
			const std::string& algorithm) {
		manifestEntry entry;
		entry.path = written;
		if(!mark.empty()) entry.path = unescaped(written);
		entry.written = written;
		entry.digest = text::lower(digest);
		entry.algorithm = algorithm;
		return entry;
	}

	// Nothing when the line is no checksum line.
	std::optional<manifestEntry> parsed(const std::string& line) {
		if(const auto tagged = regex::first(TAGGED_LINE, line)) {
			return entryOf((*tagged)[1], (*tagged)[3], (*tagged)[4], text::lower((*tagged)[2]));
		}
		const auto plain = regex::first(GNU_LINE, line);
		if(!plain) return std::nullopt;
		const std::string algorithm = digestCheck::algorithmOf((*plain)[2]);
		if(algorithm.empty()) return std::nullopt;
		return entryOf((*plain)[1], (*plain)[3], (*plain)[2], algorithm);
	}

	// An absolute path as it is; a relative one beside the manifest, else in the caller's folder.
	std::string located(const std::string& path, const std::string& folder) {
		const std::string beside = givenPath::under(folder, path);
		// One in a folder one may not enter may well be there.
		if(files::linkStatus(beside) || errno == EACCES) return beside;
		return givenPath::under(callerFolder::path(), path);
	}

	std::string unreadable(const std::string& reason) {
		return "cannot be read: " + reason;
	}

	void compareDigests(std::vector<manifestEntry>& entries) {
		std::vector<manifestEntry*> present;
		std::vector<digestJob> jobs;
		for(manifestEntry& entry : entries) {
			const std::optional<struct stat> status = files::status(entry.path);
			if(!status) {
				if(errno == ENOENT || errno == ENOTDIR) continue;
				entry.state = outcome::FAILED;
				entry.problem = unreadable(files::lastProblem());
				continue;
			}
			if(!pathKind::isFile(*status)) {
				entry.state = outcome::FAILED;
				entry.problem = "it is a " + pathKind::word(*status);
				continue;
			}
			present.push_back(&entry);
			jobs.push_back({entry.path, entry.algorithm, static_cast<long long>(status->st_size)});
		}
		const std::vector<fileDigest> digests = fileDigests::of(jobs);
		for(std::size_t index = 0; index < digests.size(); index++) {
			present[index]->state = outcome::FAILED;
			if(digests[index].hex.empty()) present[index]->problem = unreadable(digests[index].problem);
			if(digests[index].hex == present[index]->digest) present[index]->state = outcome::OK;
		}
	}

	// "all OK", or "2 OK, 1 FAILED, 1 MISSING".
	std::string countsOf(const std::vector<manifestEntry>& entries) {
		Strings parts;
		for(const outcome state : {outcome::OK, outcome::FAILED, outcome::MISSING}) {
			const auto count = std::count_if(entries.begin(), entries.end(),
				[state](const manifestEntry& entry) { return entry.state == state; });
			if(count > 0) parts.push_back(std::to_string(count) + " " + wordOf(state));
		}
		if(entries[0].state == outcome::OK && parts.size() == 1) return "all OK";
		return text::join(", ", parts);
	}

	struct manifestLines {
		std::vector<manifestEntry> entries;
		// The numbers of the lines that are no checksum lines.
		Strings malformed;
	};

	manifestLines linesOf(const std::string& manifest) {
		const std::unique_ptr<byteStream> stream = byteStream::ofFile(manifest);
		// In full, as a relative path may have been resolved against another folder than the reader thinks.
		if(!stream) fail("cannot read the manifest " + shownPath::onOneLine(manifest) + ": " + files::lastProblem());
		manifestLines lines;
		long long number = 0;
		std::string line;
		while(stream->nextLine(line)) {
			number++;
			line = text::trimRight(line, "\r\n");
			if(text::trim(line).empty() || line[0] == '#') continue;
			std::optional<manifestEntry> entry = parsed(line);
			if(!entry) {
				lines.malformed.push_back(std::to_string(number));
				continue;
			}
			entry->path = located(entry->path, files::folderOf(manifest));
			lines.entries.push_back(*entry);
		}
		if(stream->isSound()) return lines;
		fail("cannot read all of the manifest " + shownPath::of(manifest) + ": " + files::lastProblem());
	}
}

int hashManifestCheck::report(const std::string& manifest) {
	auto [entries, malformed] = linesOf(manifest);
	const std::string shown = shownPath::of(manifest);
	if(entries.empty()) fail(shown + " holds no checksum lines (HASH  path, HASH *path or SHA256 (path) = HASH)");
	compareDigests(entries);
	const std::string count = quantity::of(entries.size(), "file", "files");
	ftReport::verdict("checked " + count + " against " + shown + ": " + countsOf(entries));
	for(const manifestEntry& entry : entries) {
		const std::string state = wordOf(entry.state);
		std::string reason;
		if(!entry.problem.empty()) reason = " (" + entry.problem + ")";
		ftReport::row(entry.written + ": " + state + reason + "\n", entry.written + "\t" + state + "\n");
	}
	if(!malformed.empty()) {
		ftReport::note("skipped " + quantity::of(malformed.size(), "line that is not a checksum line",
			"lines that are not checksum lines") + ": " + briefList::of(malformed));
	}
	const bool allHold = std::all_of(entries.begin(), entries.end(),
		[](const manifestEntry& entry) { return entry.state == outcome::OK; });
	if(!allHold) return FT_NO_MATCH;
	return FT_OK;
}
