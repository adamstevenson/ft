#include "archivePacking.h"

#include "absentPaths.h"
#include "archiveKind.h"
#include "compression.h"
#include "descent.h"
#include "fail.h"
#include "files.h"
#include "fileTree.h"
#include "ftReport.h"
#include "givenPath.h"
#include "linkChain.h"
#include "newFileMode.h"
#include "pathKind.h"
#include "process.h"
#include "programStream.h"
#include "replacedFile.h"
#include "replacementFile.h"
#include "shownPath.h"
#include "wording.h"

#include <algorithm>
#include <cerrno>
#include <unordered_set>

namespace {
	constexpr std::size_t SHOWN_OF_LONG_PATH = 60;

	// Absolute source path => its name in the archive.
	using namedSources = orderedMap<std::string, std::string>;

	// A name that starts with a dash would be read as an option.
	std::string safeName(const std::string& name) {
		if(text::startsWith(name, "-")) return "./" + name;
		return name;
	}

	// tar takes what comes before a colon for another computer, unless a slash comes first.
	std::string localPath(const std::string& path) {
		if(text::startsWith(path, "/")) return path;
		return "./" + path;
	}

	// GNU tar reads \056 in a name on its command line as a dot, and would pack another file. The other tars take the
	// name as it is, and do not know the option against it.
	bool wouldUnquote(const namedSources& sources) {
		const Strings paths = sources.keys();
		const bool hasBackslash = std::any_of(paths.begin(), paths.end(),
			[](const std::string& path) { return text::contains(path, "\\"); });
		if(!hasBackslash) return false;
		const process::result version = process::run({.command = {"tar", "--version"}});
		if(!version.started) fail("could not start tar: " + files::lastProblem());
		return text::contains(version.output, "GNU tar");
	}

	// The tar program packs, so modes, links and long names come out the way every tar reads them.
	Strings tarCommand(const std::string& target, const namedSources& sources) {
		Strings command = {"tar", "-c", "-f", target};
		if(wouldUnquote(sources)) command.push_back("--no-unquote");
		for(const auto& [absolute, name] : sources) {
			command.insert(command.end(), {"-C", files::folderOf(absolute), safeName(name)});
		}
		return command;
	}

	// A program that a signal ends says nothing itself.
	[[noreturn]] void failPacking(const std::string& said, int exit) {
		if(!said.empty()) fail("tar could not pack: " + said);
		fail("tar could not pack: it ended with exit code " + std::to_string(exit) + " and said nothing");
	}

	// A stream to compress, and what a failure to read it calls it.
	struct namedContent {
		byteStream& stream;
		std::string name;
	};

	// The failures name the archive as it was given, and not the file that is to take its place.
	void writeCompressed(replacementFile& archive, const namedContent& content, const std::string& format,
		const std::string& shown) {
		const std::unique_ptr<byteStream> packed = compression::packed(byteStream::relaying(content.stream), format);
		if(archive.append(*packed)) return;
		if(!content.stream.isSound()) fail("cannot read " + content.name + ": " + files::lastProblem());
		fail("cannot write " + shown + ": " + files::lastProblem());
	}

	void writeTar(replacementFile& archive, const namedSources& sources) {
		const process::result packed = process::run({.command = tarCommand(localPath(archive.path()), sources)});
		if(!packed.started) fail("could not start tar: " + files::lastProblem());
		if(packed.exit != 0) failPacking(text::trim(packed.errors), packed.exit);
	}

	// Compressed here, as tar itself needs the program of each format.
	void writeCompressedTar(replacementFile& archive, const namedSources& sources, const std::string& format,
		const std::string& shown) {
		programStream tar(tarCommand("-", sources));
		writeCompressed(archive, {tar, "what tar packs"}, format, shown);
		const int exit = tar.finish();
		if(exit != 0) failPacking(tar.said(), exit);
	}

	class packing {
	public:
		explicit packing(const std::string& archive) : archive(archive), kind(archiveKind::of(archive)),
			format(archiveKind::compressionOf(archive)), target(linkChain::followed(archive)) {
			if(!compression::isWritten(format)) {
				fail(shownPath::of(archive) + ": " + format + " is only read here; .xz holds the same compression");
			}
			if(target.empty()) {
				fail(shownPath::of(archive) + " " + linkChain::of(archive).deadEndText() + "; nothing was written");
			}
			givenPath::requireCreatable(archive);
			const std::string folder = files::folderOf(target);
			if(!files::isFolder(folder)) fail("the folder " + shownPath::of(folder) + " does not exist");
		}

		void addSource(const std::string& source) {
			const std::optional<struct stat> status = files::linkStatus(source);
			if(!status) fail(absentPaths::words({source}));
			if(S_ISSOCK(status->st_mode)) {
				fail("cannot pack " + shownPath::of(source) + ": it is a socket, which no archive holds");
			}
			const std::string absolute = absoluteOf(source);
			const std::string name = files::nameOf(absolute);
			if(!namesTaken.insert(name).second) {
				fail("two paths are named " + shownPath::onOneLine(name)
					+ ", and an archive cannot hold both at its top");
			}
			refuseSelf(absolute);
			sources[absolute] = name;
			collect({absolute, name});
		}

		void write(bool isForced) {
			const std::string shown = shownPath::of(archive);
			if(kind == archiveKind::COMPRESSED_FILE) requireOneFile();
			requireFileBehindLink();
			const bool existed = fileTree::occupied(target);
			if(fileTree::isFolder(target)) fail(shown + " is a folder; name the archive to create");
			if(existed && !isForced) fail(shown + " already exists; pass force to replace it");
			const mode_t mode = modeToGive();
			standingFile standing = standingFile::refused;
			if(isForced) standing = standingFile::replaced;
			replacementFile partial(target, standing);
			if(partial.path().empty()) fail("cannot write " + shown + ": " + files::lastProblem());
			fillIn(partial);
			const replacedFile old(target, archive);
			if(!old.giveWayTo(partial, mode)) {
				if(errno == EEXIST && !isForced) {
					fail(shown + " was made by another program meanwhile; nothing was written; pass force to replace it");
				}
				fail("cannot write " + shown + ": " + files::lastProblem());
			}
			report(existed);
			const std::string ownerNote = old.ownerNote();
			if(!ownerNote.empty()) ftReport::note(ownerNote);
		}

	private:
		struct packedPath {
			std::string path;
			// In the archive.
			std::string name;
		};
		using openFolders = descent<packedPath, std::string>;

		std::string archive;
		std::string kind;
		// The compression, '' for none.
		std::string format;
		// Where the archive goes: the path given, or the file a link there leads to. A rename over the link would leave
		// that file as it was.
		std::string target;
		namedSources sources;
		std::unordered_set<std::string> namesTaken;
		std::vector<archiveMember> members;
		transferTally tally;
		// Met in the folders packed. tar passes them over, and a zip has no entry for one.
		Strings sockets;
		// Those the tar program packs though they cannot be looked at here, as a path too long, each with the reason.
		Strings uncounted;

		// A link may lead to a device or a folder, whose place no archive is to take.
		void requireFileBehindLink() const {
			if(target == archive) return;
			const std::optional<struct stat> status = files::status(target);
			if(!status || pathKind::isFile(*status)) return;
			fail(shownPath::of(archive) + " is a symlink to " + shownPath::of(target) + ", which is "
				+ pathKind::phrase(*status) + ", not a file; nothing was written");
		}

		void requireOneFile() const {
			const std::string wanted = shownPath::of(archive) + " would hold one compressed file, ";
			if(members.size() != 1 || members[0].type != archiveEntry::kind::file) {
				fail(wanted + "not a folder, a link or several; name it .tar" + compression::suffixFor(format)
					+ " or .zip to pack those");
			}
			// Reading a named pipe waits for a writer that may never come, and a device may have no end.
			const std::optional<struct stat> status = files::status(members[0].path);
			if(!status || pathKind::isFile(*status)) return;
			fail(wanted + "and " + shownPath::of(members[0].path) + " is a " + pathKind::word(*status));
		}

		void fillIn(replacementFile& partial) const {
			if(kind == archiveKind::ZIP) {
				zipArchive::write(partial.path(), members);
			} else if(kind == archiveKind::COMPRESSED_FILE) {
				const std::string source = shownPath::of(members[0].path);
				const std::unique_ptr<byteStream> content = byteStream::ofFile(members[0].path);
				if(!content) fail("cannot read " + source + ": " + files::lastProblem());
				writeCompressed(partial, {*content, source}, format, shownPath::of(archive));
			} else if(format.empty()) {
				writeTar(partial, sources);
			} else {
				writeCompressedTar(partial, sources, format, shownPath::of(archive));
			}
		}

		// That of the archive it replaces, so one kept private stays so; else a new file's.
		mode_t modeToGive() const {
			const std::optional<struct stat> replaced = files::status(target);
			if(replaced) return pathKind::modeOf(*replaced);
			return newFileMode::allowed(0666);
		}

		// A folder by its real path, so "." packs under its own name; a file or link keeps its name.
		static std::string absoluteOf(const std::string& source) {
			if(fileTree::isFolder(source)) return files::resolved(source).value_or("");
			return fileTree::located(source);
		}

		void refuseSelf(const std::string& absolute) const {
			refusePlace(archive, absolute);
			if(target != archive) refusePlace(target, absolute);
		}

		void refusePlace(const std::string& place, const std::string& absolute) const {
			const std::string own = fileTree::located(place);
			if(own == absolute) fail(shownPath::of(archive) + " cannot pack itself");
			if(!fileTree::isFolder(absolute) || !files::isInside(own, absolute)) return;
			fail(shownPath::of(place) + " would be inside " + shownPath::of(absolute)
				+ ", which it packs; write it elsewhere");
		}

		void collect(const packedPath& source) {
			openFolders way;
			collectOne(source, way);
			while(way.next()) {
				const packedPath& folder = way.folder();
				collectOne({folder.path + "/" + way.entry(), folder.name + "/" + way.entry()}, way);
			}
		}

		// What a folder holds comes next on the way.
		void collectOne(const packedPath& source, openFolders& way) {
			const auto& [path, name] = source;
			const std::optional<struct stat> status = files::linkStatus(path);
			if(!status) {
				leaveUncounted(path, files::lastProblem());
				return;
			}
			if(S_ISSOCK(status->st_mode)) {
				sockets.push_back(path);
				return;
			}
			if(pathKind::isLink(*status)) {
				members.push_back({path, name, archiveEntry::kind::link});
				tally.countLink();
				return;
			}
			if(!pathKind::isFolder(*status)) {
				members.push_back({path, name, archiveEntry::kind::file});
				tally.countFile(static_cast<long long>(status->st_size));
				return;
			}
			members.push_back({path, name, archiveEntry::kind::folder});
			tally.countFolder();
			way.enter(source, fileTree::entries(path));
		}

		void leaveUncounted(const std::string& path, const std::string& reason) {
			if(kind == archiveKind::ZIP) fail("cannot read " + shownPath::of(path) + ": " + reason);
			uncounted.push_back(utf8Text::clipped(shownPath::of(path), SHOWN_OF_LONG_PATH) + " (" + reason + ")");
		}

		void report(bool isReplacement) const {
			const long long size = files::size(archive);
			const std::string shown = shownPath::of(archive);
			std::string text = "created " + shown + " (" + byteSize::exactWithin(size) + ") from "
				+ briefList::ofPaths(sources.keys())
				+ ": "
				+ tally.label();
			if(isReplacement) text += "; replaced the archive that was there";
			ftReport::verdict(text);
			ftReport::row("", shown + "\t" + std::to_string(size) + "\n");
			ftReport::file(archive);
			if(!uncounted.empty()) {
				ftReport::note("the counts leave out " + quantity::of(uncounted.size(), "path", "paths")
					+ " and what lies below, which tar packed as well: " + briefList::of(uncounted));
			}
			if(sockets.empty()) return;
			ftReport::note("left out " + quantity::of(sockets.size(), "socket", "sockets")
				+ ", which no archive holds: " + briefList::ofPaths(sockets));
		}
	};
}

int archivePacking::run(const std::string& archive, const Strings& sources, bool isForced) {
	if(sources.empty()) fail("create needs paths: the files and folders to pack");
	packing packed(givenPath::tidy(archive));
	for(const std::string& source : sources) packed.addSource(givenPath::tidy(source));
	packed.write(isForced);
	return FT_OK;
}
