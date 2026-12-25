#include "fileProbe.h"

#include "decodedFile.h"
#include "fail.h"
#include "files.h"
#include "linkChain.h"
#include "pathKind.h"
#include "pathGlob.h"
#include "regex.h"
#include "shownPath.h"
#include "toolMentions.h"
#include "wording.h"

#include <cerrno>

namespace {
	constexpr std::size_t LONGEST_PLAUSIBLE_PATH = 120;
	constexpr long long MOST_PLAUSIBLE_SPACES = 2;
	constexpr std::size_t PREVIEW_BYTES = 60;
	const std::string WHITESPACE = "~\\s~";

	// "/home/you/no such place" does, where there is a /home. Text rarely does, however much it is like a path.
	bool startsInAFolder(const std::string& path) {
		const std::size_t end = path.find('/', 1);
		return end != text::npos && end > 0 && path.substr(0, end) != "/" && files::isFolder(path.substr(0, end));
	}

	bool looksLikeText(const std::string& path) {
		if(text::contains(path, "\n")) return true;
		const bool isUnlikely = path.size() > LONGEST_PLAUSIBLE_PATH
			|| text::countOf(path, " ") > MOST_PLAUSIBLE_SPACES;
		return isUnlikely && !startsInAFolder(path);
	}

	// A pipe, a device or a socket, which is there and holds no text to go back in.
	std::string otherKindReason(const std::string& path, const struct stat& status) {
		std::string reason = path + " is " + pathKind::phrase(status) + ", and a regular file is needed";
		if(S_ISFIFO(status.st_mode)) reason += ": save what comes through it in a file first";
		return reason;
	}

	// A missing path is usually one of two mistakes: the wrong working directory, or replacement text that landed
	// in the file slot.
	std::string missingFileReason(const std::string& path) {
		if(files::isLink(path)) {
			const linkChain chain = linkChain::of(path);
			if(!chain.resolves()) return shownPath::of(path) + " " + chain.deadEndText();
		}
		if(files::isFolder(path)) {
			return "this is a folder, and a file is needed: " + path
				+ toolMentions::advice("\n  ft find lists the files in it");
		}
		if(looksLikeText(path)) {
			return "this looks like text, not a path: '"
				+ text::replace("\n", " ", path.substr(0, utf8Text::charStart(path, PREVIEW_BYTES))) + "...'\n  "
				+ toolMentions::advice("did you mean ft batch, which reads the edits from stdin, or ")
				+ "are the arguments out of order?";
		}
		const std::optional<struct stat> status = files::status(path);
		if(status) return otherKindReason(path, *status);
		if(errno != ENOENT && errno != ENOTDIR) return "cannot read: " + path + ": " + files::lastProblem();
		std::string reason = "no such file: " + path + "\n  looked in " + files::currentFolder()
			+ " — pass an absolute path if that is the wrong directory";
		if(pathGlob::isPattern(path)) {
			reason += "\n  a glob is not expanded here, so name each file"
				+ toolMentions::advice("; ft find lists those it stands for");
		}
		if(regex::matches(WHITESPACE, path)) {
			reason += "\n  the name contains whitespace — it looks like content, not a file name; "
				"check quoting and flag order";
		}
		return reason;
	}

	std::string terminatorOf(std::string_view sample) {
		const std::size_t newline = sample.find('\n');
		if(newline != text::npos && newline > 0 && sample[newline - 1] == '\r') return "\r\n";
		return "\n";
	}

	// Committing renames a temporary file over the path, which would replace the link itself and orphan its target.
	std::string withoutLink(const std::string& path) {
		const std::string target = linkChain::followed(path);
		if(target.empty()) fail(missingFileReason(path));
		return target;
	}
}

fileProbe::fileProbe(const std::string& path, const std::string& terminator)
	: ownPath(path), byteCount(files::size(path)), lineEnding(terminator) {}

fileProbe fileProbe::probe(const std::string& path) {
	const std::string target = withoutLink(path);
	if(!files::isFile(target)) fail(missingFileReason(target));
	const std::optional<std::string> sample = files::readPart(target, 0, decodedFile::SNIFF_BYTES);
	if(!sample) fail("cannot read: " + target + ": " + files::lastProblem());
	if(decodedFile::looksBinary(*sample)) fail("refusing binary file: " + target);
	return fileProbe(target, terminatorOf(*sample));
}

fileProbe fileProbe::ofDecodedText(const std::string& path) {
	if(!files::isFile(path)) fail(missingFileReason(path));
	return fileProbe(withoutLink(path), "\n");
}

std::vector<fileProbe> fileProbe::probeAll(const Strings& paths) {
	std::vector<fileProbe> probes;
	for(const std::string& path : paths) probes.push_back(probe(path));
	return probes;
}
