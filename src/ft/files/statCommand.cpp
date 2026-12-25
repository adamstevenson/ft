#include "absentPaths.h"
#include "allocatedSize.h"
#include "argParser.h"
#include "commands.h"
#include "deviceNumber.h"
#include "fail.h"
#include "fileAttributes.h"
#include "files.h"
#include "fileTree.h"
#include "ftReport.h"
#include "ftSchema.h"
#include "gitStatesByFolder.h"
#include "givenPath.h"
#include "hardLinkNames.h"
#include "linkChain.h"
#include "modeWords.h"
#include "mountTable.h"
#include "numbers.h"
#include "openFiles.h"
#include "pastMoment.h"
#include "pathGlob.h"
#include "pathKind.h"
#include "procTable.h"
#include "regex.h"
#include "shownPath.h"
#include "textFacts.h"
#include "toolMentions.h"
#include "unreadableFolder.h"
#include "wallClock.h"
#include "wording.h"

namespace {
	// ft stat looks for a path's holders on every call, so the look is bounded: on a box with more open
	// descriptors than this, the scan stops here.
	constexpr long long HELD_SCAN_LIMIT = 50000;
	// Holders named on the held line; ft ps holding= lists them all.
	constexpr std::size_t HOLDERS_SHOWN = 3;
	constexpr std::size_t HOLDER_CLIP = 60;
	// The line count is in the sentence already, and LF endings with a final newline are the usual case.
	const std::string USUAL_CONTENT = "~^text, |, [\\d,]+ lines?$|, LF line endings|, ends with a newline~";

	using factLines = orderedMap<std::string, std::string>;

	struct story {
		std::string path;
		std::string sentence;
		factLines facts;
		std::string brief;
		std::string record;
	};

	// What is looked up once for all the paths of a call.
	struct sharedLookups {
		openFiles holders;
		hardLinkNames hardLinks;
		gitStatesByFolder git;
	};

	long long bytesOf(const struct stat& status) {
		return static_cast<long long>(status.st_size);
	}

	std::string sizeWithScale(long long bytes) {
		return numbers::grouped(bytes) + " bytes (" + byteSize::label(bytes) + ")";
	}

	std::string modifiedAgo(const struct stat& status) {
		return "modified " + duration::ago(status.st_mtime);
	}

	std::string ownerAndGroup(const struct stat& status) {
		return fileAttributes::userName(status.st_uid) + ":" + fileAttributes::groupName(status.st_gid);
	}

	// "6 entries (3 files, 3 links)"
	std::string folderContents(const std::string& path) {
		const std::optional<Strings> names = files::names(path);
		if(!names) return "entries that cannot be listed (" + unreadableFolder::accessWords(path) + ")";
		if(!unreadableFolder::canEnter(path)) {
			return quantity::readable(std::ssize(*names), "name", "names")
				+ ", whose entries cannot be looked at ("
				+ unreadableFolder::accessWords(path) + ")";
		}
		orderedMap<std::string, long long> kinds;
		long long count = 0;
		for(const std::string& name : *names) {
			const std::optional<struct stat> entry = files::linkStatus(path + "/" + name);
			if(!entry) continue;
			std::string kind = "link";
			if(!pathKind::isLink(*entry)) kind = pathKind::word(*entry);
			kinds[kind]++;
			count++;
		}
		if(count == 0) return "no entries";
		Strings parts;
		for(const auto& [kind, number] : kinds) parts.push_back(quantity::readable(number, kind, kind + "s"));
		return quantity::readable(count, "entry", "entries") + " (" + text::join(", ", parts) + ")";
	}

	std::string fileSummary(const struct stat& status, const textFacts& content) {
		std::string kind = "binary";
		if(content.isText()) kind = quantity::readable(content.lines(), "line", "lines");
		if(!content.isReadable()) kind = "not readable";
		std::string sparse;
		if(allocatedSize::isSparse(bytesOf(status), allocatedSize::of(status))) sparse = ", sparse";
		return pathKind::phrase(status) + sparse + ", " + kind + ", " + modifiedAgo(status);
	}

	std::string kindSummary(const struct stat& status, const std::string& contents) {
		if(pathKind::isFolder(status)) return "a folder of " + contents + ", " + modifiedAgo(status);
		return pathKind::phrase(status) + ", " + modifiedAgo(status);
	}

	std::string sentenceFor(const std::string& path, const linkChain& chain, const std::string& summary) {
		const std::string shown = shownPath::of(path) + ": ";
		if(chain.loops()) return shown + "a symlink loop: " + chain.text();
		if(chain.isMagic()) return shown + chain.magicWords() + " -> " + chain.shownTarget() + ", " + summary;
		if(chain.isBroken()) return shown + "a broken symlink to " + chain.shownTarget();
		if(chain.isHidden()) return shown + "a symlink to " + chain.shownTarget() + ", " + chain.hiddenWords();
		if(chain.isLink()) return shown + "a symlink to " + summary;
		return shown + summary;
	}

	// What a /proc link reaches, and for a deleted file why its space is still taken.
	std::string magicNote(const linkChain& chain) {
		const std::string words = "a /proc link: it reaches what the process holds open, whatever the target text says";
		if(!text::endsWith(chain.firstTarget(), openFiles::DELETED)) return words;
		return words + "; the file is deleted, and its space is freed only when the process closes it";
	}

	// The chain with where it ends, what is there, and how its targets are written: "a -> b (final: x/b,
	// a file of 6B; relative target, read from the link's folder)".
	std::string chainText(const linkChain& chain) {
		if(chain.loops()) return chain.text() + " (a loop: it never reaches a file)";
		if(chain.isMagic()) return chain.magicWords() + " -> " + chain.shownTarget() + " (" + magicNote(chain) + ")";
		const std::string final = shownPath::of(chain.finalPath());
		if(chain.isBroken()) return chain.text() + " (broken: " + final + " does not exist; " + chain.targetWords() + ")";
		if(chain.isHidden()) {
			return chain.text() + " (final: " + final + ", " + chain.hiddenWords() + "; " + chain.targetWords() + ")";
		}
		return chain.text() + " (final: " + final + ", " + pathKind::of(chain.finalPath()) + "; " + chain.targetWords() + ")";
	}

	// "4,096 bytes (4KB); sparse: 64MB apparent, 64MB never written" when the disk holds much less or
	// more than the apparent size; '' when they agree, as they do for most files.
	std::string onDiskText(const struct stat& status) {
		const long long allocated = allocatedSize::of(status);
		if(!pathKind::isFile(status) || !allocatedSize::differs(bytesOf(status), allocated, 1)) return "";
		const std::string size = sizeWithScale(allocated);
		if(!allocatedSize::isSparse(bytesOf(status), allocated)) return size + ", more than its size: preallocated";
		return size + "; sparse: " + byteSize::label(bytesOf(status) - allocated) + " of its size is holes never written";
	}

	// "alice:alice (uid 1000, gid 1000); you can read and write it"
	std::string ownerText(const std::string& path, const struct stat& status) {
		Strings can;
		if(files::isReadable(path)) can.push_back("read");
		if(files::isWritable(path)) can.push_back("write");
		if(files::isExecutable(path)) {
			if(pathKind::isFolder(status)) {
				can.push_back("enter");
			} else {
				can.push_back("execute");
			}
		}
		std::string access = "you cannot read or write it";
		if(!can.empty()) access = "you can " + briefList::joined(can) + " it";
		return ownerAndGroup(status) + " (uid " + std::to_string(status.st_uid)
			+ ", gid " + std::to_string(status.st_gid) + "); " + access;
	}

	// What git sees of the path when it says something: "modified", "untracked", "ignored", or for a
	// folder how many changed paths it holds; '' for a clean path and outside a repository.
	std::string gitText(gitStatesByFolder& known, const std::string& path, bool isFolder) {
		std::string folder = path;
		if(!isFolder) folder = files::folderOf(path);
		const gitStates& git = known.of(folder);
		const std::string state = git.of(path);
		if(!state.empty() || !isFolder || !git.knows()) return state;
		const long long changed = git.changedInside(path);
		if(changed == 0) return "";
		return quantity::of(changed, "changed path", "changed paths") + " inside";
	}

	// "open by pid 812 (php worker.php, fd 6, append)", or "open by 3 processes: pid 812 (...), ..."; '' when
	// nothing holds the path, as for most. A working directory is left out: a shell sitting in a folder
	// says nothing about the folder.
	std::string heldText(const openFiles& holders, const std::string& path) {
		orderedMap<long long, Strings> descriptorsByPid;
		for(const openHandle& handle : holders.on(pathScope::exactly({path}))) {
			if(handle.fd != "cwd") descriptorsByPid[handle.pid].push_back("fd " + handle.fd + ", " + handle.mode);
		}
		if(descriptorsByPid.empty()) return "";
		Strings named;
		for(const auto& [pid, descriptors] : descriptorsByPid) {
			if(named.size() == HOLDERS_SHOWN) break;
			const std::string command = utf8Text::middleClipped(procTable::commandLine(pid), HOLDER_CLIP);
			named.push_back("pid " + std::to_string(pid) + " (" + command + ", " + text::join("; ", descriptors) + ")");
		}
		const std::size_t count = descriptorsByPid.size();
		if(count == 1) return "open by " + named[0];
		const std::string holding = "open by " + procTable::counted(count) + ": " + text::join(", ", named);
		if(count <= HOLDERS_SHOWN) return holding;
		return holding + ", " + std::to_string(count - HOLDERS_SHOWN) + " more"
			+ toolMentions::advice(" (ft_ps holding=...)");
	}

	void addTimes(factLines& facts, const struct stat& status) {
		facts["modified"] = pastMoment::shown(static_cast<long long>(status.st_mtime));
		facts["changed"] = pastMoment::shown(static_cast<long long>(status.st_ctime));
		facts["accessed"] = pastMoment::shown(static_cast<long long>(status.st_atime));
		facts["inode"] = std::to_string(status.st_ino)
			+ ", " + quantity::of(status.st_nlink, "hard link", "hard links");
	}

	std::string deviceText(const std::string& path, const struct stat& status) {
		const mountTable::mount mount = mountTable::holding(path);
		return deviceNumber::text(status.st_dev) + ", mounted at " + mount.point + " (" + mount.type + ")";
	}

	// ", read-only for you" or ", not readable by you"; '' for a path you can read and write, as most are.
	std::string accessWarning(const std::string& path) {
		if(!files::exists(path)) return "";
		if(!files::isReadable(path)) return ", not readable by you";
		if(!files::isWritable(path)) return ", read-only for you";
		return "";
	}

	// "a.php: a file of 2KB, 50 lines, modified 1m ago; rw-r--r-- 644 alice:alice; UTF-8, LF line endings,
	// ends with a newline": the sentence, then mode and owner, then each fact that is not the common case.
	std::string briefLine(const story& told, const struct stat& status) {
		Strings parts = {told.sentence,
			fileAttributes::permissions(status.st_mode) + " " + ownerAndGroup(status) + accessWarning(told.path)};
		const std::string content = regex::replace(USUAL_CONTENT, "", told.facts.get("content"));
		if(!content.empty()) parts.push_back(content);
		for(const char* label : {"links", "on disk", "names", "git", "held"}) {
			if(told.facts.has(label)) parts.push_back(std::string(label) + " " + told.facts.get(label));
		}
		return text::join("; ", parts);
	}

	// A symlink that resolves is described by its final target; a broken one, or a loop, by itself.
	story described(const std::string& path, sharedLookups& lookups, bool isDetailed) {
		const linkChain chain = linkChain::of(path);
		std::optional<struct stat> found = files::linkStatus(path);
		if(chain.resolves()) found = files::status(path);
		if(!found) fail(absentPaths::words({path}));
		const struct stat& status = *found;
		const bool isFolder = pathKind::isFolder(status);
		std::string contents;
		if(isFolder) contents = folderContents(path);

		story told;
		told.path = path;
		const auto addIfAny = [&told](const std::string& label, const std::string& value) {
			if(!value.empty()) told.facts[label] = value;
		};
		if(chain.isLink()) told.facts["links"] = chainText(chain);
		told.facts["type"] = pathKind::word(status);
		told.facts["size"] = contents;
		if(!isFolder) told.facts["size"] = sizeWithScale(bytesOf(status));
		addIfAny("on disk", onDiskText(status));
		told.facts["mode"] = fileAttributes::permissions(status.st_mode) + ": " + modeWords::of(status.st_mode);
		told.facts["owner"] = ownerText(path, status);
		if(isDetailed) addTimes(told.facts, status);
		if(status.st_nlink > 1 && !isFolder) told.facts["names"] = lookups.hardLinks.text(path, status);
		if(isDetailed) told.facts["device"] = deviceText(path, status);
		addIfAny("git", gitText(lookups.git, path, isFolder));

		std::string summary = kindSummary(status, contents);
		if(pathKind::isFile(status)) {
			const textFacts content = textFacts::read(path, bytesOf(status));
			told.facts["content"] = content.text();
			summary = fileSummary(status, content);
		}
		addIfAny("held", heldText(lookups.holders, path));
		told.sentence = sentenceFor(path, chain, summary);
		told.brief = briefLine(told, status);
		told.record = path + "\t" + pathKind::word(status) + "\t" + std::to_string(bytesOf(status))
			+ text::format("\t%03o\t", static_cast<unsigned>(pathKind::modeOf(status)))
			+ wallClock::format("c", static_cast<long long>(status.st_mtime)) + "\n";
		return told;
	}

	// The paths a call names: each as given, a glob's matches in its place, and those that name nothing with why.
	class namedPaths {
	public:
		Strings found;
		Strings missing;
		// The files a glob passed over only for their letter case.
		caseMisses passedOver;

		explicit namedPaths(const Strings& given) {
			for(const std::string& path : given) add(path);
			found = distinct(found);
		}

		// "3 paths, 1 missing"
		std::string counted() const {
			const std::string count = quantity::of(found.size() + missing.size(), "path", "paths");
			if(missing.empty()) return count;
			return count + ", " + std::to_string(missing.size()) + " missing";
		}

	private:
		void add(const std::string& given) {
			const std::string path = givenPath::tidy(given);
			if(fileTree::occupied(path)) {
				found.push_back(path);
				return;
			}
			if(!pathGlob::isPattern(path)) {
				missing.push_back(absentPaths::words({path}));
				return;
			}
			const std::optional<ftError> unmatched = failureOf([&]() {
				const Strings matches = pathGlob::expandNoting(given, passedOver);
				found.insert(found.end(), matches.begin(), matches.end());
			});
			if(unmatched) missing.push_back(unmatched->message);
		}

		static Strings distinct(const Strings& paths) {
			orderedMap<std::string, bool> once;
			for(const std::string& path : paths) once[path] = true;
			return once.keys();
		}
	};

	// One line per path: the path's own line as the verdict when there is one, else "N paths" and a row each.
	void reportBrief(const std::vector<story>& stories, const std::string& count, bool isOne) {
		if(isOne) {
			ftReport::verdict(stories[0].brief);
		} else {
			ftReport::verdict(count);
		}
		for(const story& told : stories) {
			std::string shown;
			if(!isOne) shown = told.brief + "\n";
			ftReport::row(shown, told.record);
			if(files::isFile(told.path)) ftReport::file(told.path);
		}
	}

	void reportDetail(const std::vector<story>& stories, const std::string& count, bool isOne) {
		if(isOne) {
			ftReport::verdict(stories[0].sentence);
		} else {
			ftReport::verdict(count);
		}
		bool isFirst = true;
		for(const story& told : stories) {
			if(!isFirst) ftReport::label("\n");
			if(!isOne) ftReport::label(told.sentence + "\n");
			for(const auto& [label, value] : told.facts) ftReport::label(text::padRight(label, 9) + " " + value + "\n");
			ftReport::row("", told.record);
			if(files::isFile(told.path)) ftReport::file(told.path);
			isFirst = false;
		}
	}

	class statCommand : public ftCommand {
	public:
		std::string name() const override;
		std::string summary() const override;
		std::string helpText() const override;
		Json spec() const override;
		int run(const Strings& arguments) override;
	};
}

commands::Made commands::stat() {
	return std::make_unique<statCommand>();
}

std::string statCommand::name() const {
	return "stat";
}

std::string statCommand::summary() const {
	return "what each path is: kind, size, age, mode, owner and encoding, or with --detail every fact";
}

std::string statCommand::helpText() const {
	return "usage: ft stat [--detail] <path...>\n\n"
		"Describes each path on one line: kind, size, line count, age, mode, owner, encoding and what is\n"
		"unusual of its line endings, and where there are any its symlink chain, its other hard links, the\n"
		"programs that hold it open and what git sees of a changed, untracked or ignored path.\n\n"
		"--detail gives a sentence, then a line for every fact: also the mode and what you may do with the\n"
		"path in words, times as dates and ages, inode, device and mount.\n\n"
		"A glob stands for its matches; a missing path is named after the others.\n\n"
		+ argParser::optionsHelp(spec());
}

Json statCommand::spec() const {
	return Json::object({
		{"tool", "stat"},
		{"input", "paths"},
		{"synonyms", Json::object({{"file", "paths"}, {"path", "paths"}})},
		{"data", "path, type, bytes, octal mode, mtime ISO"},
		{"examples", Json::list({Json::object({{"args", Json::list({"{dir}/notes.txt", "{dir}/sub"})},
			{"expect", "result"}})})},
		{"description", "Describe paths (stat, file, readlink -f, wc -l): one line each with kind, size, lines, age, "
			"mode, owner, encoding and endings, plus the link chain, git state and open holders when there are any. "
			"detail=true adds every fact: times, inode, hard links, mount, access in words."},
		{"params", Json::object({
			{"paths", sharedParams::param("paths", Json::object({{"cli", "positional"}, {"path", true}, {"required", true}}))},
			{"detail", Json::object({{"type", "boolean"}, {"cli", "--detail"}, {"description", "Every fact, a line each"}})},
		})},
		{"records", true},
	});
}

int statCommand::run(const Strings& arguments) {
	const parsedArguments parsed = argParser::parseSpec(spec(), arguments);
	if(parsed.positional.empty()) fail("usage: ft stat [--detail] <path...>");
	const namedPaths paths(parsed.positional);
	if(paths.found.empty()) fail(text::join("; ", paths.missing));
	const bool isDetailed = parsed.flags.has("--detail");
	sharedLookups lookups = {openFiles::scan(HELD_SCAN_LIMIT), hardLinkNames(paths.found), {}};
	std::vector<story> stories;
	for(const std::string& path : paths.found) stories.push_back(described(path, lookups, isDetailed));
	const bool isOne = stories.size() == 1 && paths.missing.empty();
	if(isDetailed) {
		reportDetail(stories, paths.counted(), isOne);
	} else {
		reportBrief(stories, paths.counted(), isOne);
	}
	for(const std::string& missing : paths.missing) ftReport::label("MISSING  " + missing + "\n");
	paths.passedOver.writeNote(pathGlob::caseSelector(paths.passedOver));
	return FT_OK;
}
