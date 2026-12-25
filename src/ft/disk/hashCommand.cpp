#include "commands.h"
#include "compareScope.h"
#include "digestCheck.h"
#include "fail.h"
#include "fileDigests.h"
#include "files.h"
#include "ftReport.h"
#include "ftSchema.h"
#include "hash.h"
#include "hashInputs.h"
#include "hashManifestCheck.h"
#include "pathScope.h"
#include "shownPath.h"
#include "skippedFolders.h"
#include "unreadFiles.h"
#include "wording.h"

#include <algorithm>
#include <map>
#include <optional>
#include <set>
#include <unordered_map>

namespace {
	// Enough of a hash to tell groups apart in a sentence; the rows carry it whole.
	constexpr std::size_t SHORT = 12;
	const std::string UNSEEN_HINT = "all=true hashes them";

	std::string shortened(const std::string& hash) {
		return hash.substr(0, SHORT) + "…";
	}

	// Files of the hashInputs, which outlives every use of them.
	using Inputs = std::vector<const hashInput*>;

	// A path as a row names it; a followed link says where it leads, so it never passes for a file.
	std::string named(const hashInput& file) {
		if(!file.isLink) return shownPath::of(file.path);
		return shownPath::of(file.path) + " -> " + shownPath::of(files::resolved(file.path).value_or(""));
	}

	// Files with the same bytes.
	struct identicalFiles {
		std::string hash;
		Inputs files;

		// The names beyond the first of each file: hard links take no space of their own.
		std::size_t extraNames() const;
		// What the copies beyond the first take.
		long long reclaimable() const {
			return static_cast<long long>(files.size() - extraNames() - 1) * files[0]->size;
		}
		// "; of these, a.cfg, b.cfg are hard links, the names of one file", '' for none. Which ones is said: told only
		// how many, Haiku took the copy for a name and left a name out.
		std::string hardLinkWords() const;
		// ", one and 2 copies" for three or more files: told only their number, a model counted the copies wrong by
		// one. '' for two, and where hard links make the names more than the copies.
		std::string copyWords() const;
		// The names of each file that has several here.
		std::vector<Strings> sharedNames() const;
	};

	// The hashes of some files, in the order they were given, and the groups they fall into. Those that cannot be read
	// are kept apart, and fail only when no file can be.
	class hashedFiles {
	public:
		hashedFiles(const Inputs& given, const std::string& algorithm);

		long long count() const { return std::ssize(files); }
		const unreadFiles& notRead() const { return unread; }
		// '' for a file that could not be read.
		std::string hashOf(const std::string& file) const;
		// "all 3 files differ", "5 files: 4 identical, 1 differs".
		std::string verdict() const;
		// "; 2 duplicate groups, 250 bytes reclaimable by keeping one of each": what a cleanup frees, the
		// size of each group's copies beyond the first, hard links not among them.
		std::string duplicateWords() const;
		void list() const;
		// The duplicate groups, the most bytes to reclaim first, each with its files and exact size; then the
		// files identical to no other on one line, since a cleanup has nothing to do with them.
		void compare() const;

	private:
		Inputs files;
		unreadFiles unread;
		std::string algorithm;
		// In the order their first files were given.
		std::vector<identicalFiles> groups;
		// For each file, the index of its group.
		std::vector<std::size_t> groupOf;
		std::unordered_map<std::string_view, std::size_t> indexOf;

		const std::string& hashAt(std::size_t index) const { return groups[groupOf[index]].hash; }
		std::string groupLine(const identicalFiles& group) const;
		std::string uniqueLine(const std::vector<identicalFiles>& unique) const;
	};

	// A followed link and the file it leads to, both given, are one file under two names: the link is
	// an alias of that file, hashed once, so it never counts as an identical copy.
	class fileAliases {
	public:
		explicit fileAliases(const std::vector<hashInput>& files);

		Inputs without(const std::vector<hashInput>& files) const;
		// "; link.jpg is an alias of a.jpg" after the counts, '' with no alias.
		std::string words() const;
		// Each alias with the hash of the file it names, marked so it is not read as a copy.
		void list(const hashedFiles& hashed) const;

	private:
		// Each alias, and the name hashed for it: the first that is not a link.
		orderedMap<std::string, std::string> hashedNames;
	};

	class hashCommand : public ftCommand {
	public:
		std::string name() const override;
		std::string summary() const override;
		std::string helpText() const override;
		Json spec() const override;
		int run(const Strings& arguments) override;
	};

	// The hash of a string exactly as given, as `printf %s text | sha256sum` prints it, with - for the name.
	int reportText(const std::string& text, const std::string& algorithm) {
		const std::string sum = hash::ofText(text, algorithm);
		ftReport::verdict(algorithm + " of the text given: "
			+ quantity::of(text.size(), "byte", "bytes")
			+ ", no newline added");
		ftReport::row(sum + "  -\n", sum + "\t-\n");
		return FT_OK;
	}

	// "; 1 missing: c.txt" after the counts, '' with none.
	std::string missingWords(const Strings& missing) {
		if(missing.empty()) return "";
		return "; " + std::to_string(missing.size()) + " missing: " + briefList::ofPaths(missing);
	}

	// "no such file: a, b", each reason with its paths.
	std::string absentSentence(const orderedMap<std::string, std::string>& missing) {
		orderedMap<std::string, Strings> pathsByReason;
		for(const auto& [path, reason] : missing) pathsByReason[reason].push_back(path);
		Strings parts;
		for(const auto& [reason, paths] : pathsByReason) parts.push_back(reason + ": " + briefList::ofPaths(paths));
		return text::join("; ", parts);
	}

	// "no file to hash: app is a link; follow=true hashes the file it leads to", or in the folders given.
	std::string nothingFound(const Strings& given, const hashInputs& inputs, const fileSelection& selection) {
		const orderedMap<std::string, linkChain>& links = inputs.links();
		std::string matching;
		if(selection.narrows()) matching = " matching " + selection.described();
		if(links.empty()) return "no file" + matching + " to hash in " + briefList::of(given);
		if(links.size() == 1 && !inputs.follows()) {
			return "no file to hash: " + shownPath::of(links.front().first) + " is a link; "
				"follow=true hashes the file it leads to";
		}
		return "no file to hash; " + inputs.linksText();
	}

	std::string nothingSentence(const Strings& given, const hashInputs& inputs, const fileSelection& selection) {
		std::string others;
		if(!inputs.otherKindsText().empty()) others = "; not a file: " + inputs.otherKindsText();
		return nothingFound(given, inputs, selection) + others + selection.unmatchedWords()
			+ selection.walk().unseenWords(UNSEEN_HINT) + inputs.caseClauses();
	}

	// What was met and not hashed, and what was not seen, after the rows.
	void writeLeftOut(const hashInputs& inputs, const fileSelection& selection) {
		if(!inputs.links().empty()) ftReport::note("not hashed, " + inputs.linksText());
		if(!inputs.otherKindsText().empty()) ftReport::note("not hashed: " + inputs.otherKindsText());
		selection.walk().notes(UNSEEN_HINT);
	}

	// "; only the 3 files given were compared; ..." on the verdict, which is the line read first: a "no duplicates"
	// that holds only among the files given reads as an answer for the folder. '' with one file, or none left out.
	std::string scopeWords(const Strings& given, long long compared, const fileSelection& selection,
			const flagValues& flags) {
		if(compared < 2) return "";
		const std::string scope = compareScope::note(given, compared, selection, flags);
		if(scope.empty()) return "";
		return "; " + scope;
	}

	int reportFiles(const Strings& given, const flagValues& flags, const std::string& algorithm) {
		fileSelection selection = fileSelection::shared(flags, skippedFolders::BULKY);
		hashInputs inputs(flags.has("--follow"), selection);
		inputs.gather(given);
		const orderedMap<std::string, std::string>& missing = inputs.missing();
		if(inputs.files().empty() && !missing.empty()) fail(absentSentence(missing));
		if(inputs.files().empty()) return ftReport::noResult(nothingSentence(given, inputs, selection));
		const bool compares = flags.has("--compare");
		const fileAliases aliases(inputs.files());
		const hashedFiles hashed(aliases.without(inputs.files()), algorithm);
		std::string verdict = hashed.verdict();
		if(hashed.count() == 1 && !compares) verdict = algorithm + " of 1 file";
		verdict += aliases.words() + missingWords(missing.keys()) + hashed.notRead().clause();
		if(hashed.count() > 1 && compares) verdict += hashed.duplicateWords();
		ftReport::verdict(verdict + selection.unmatchedWords() + scopeWords(given, hashed.count(), selection, flags));
		inputs.writeCaseNotes();
		if(compares) {
			hashed.compare();
		} else {
			hashed.list();
		}
		aliases.list(hashed);
		for(const auto& [path, reason] : missing) {
			ftReport::row("MISSING  " + shownPath::of(path) + " (" + reason + ")\n", "MISSING\t" + path + "\n");
		}
		hashed.notRead().writeNote();
		writeLeftOut(inputs, selection);
		return FT_OK;
	}

	// A digest given to check in place of a manifest: compared with the text, or with each file given.
	int checkDigest(const std::string& digest, const Strings& given, const flagValues& flags) {
		const std::string algorithm = digestCheck::algorithmOf(digest);
		const std::string asked = flags.text("--algorithm", algorithm);
		if(asked != algorithm) fail("check is a " + algorithm + " digest by its length, and algorithm is " + asked);
		if(flags.has("--text")) return digestCheck::ofText(digest, flags.text("--text"));
		if(given.empty()) fail("check is a digest, not a file here; give paths or text to compare with it");
		fileSelection selection = fileSelection::shared(flags, skippedFolders::BULKY);
		hashInputs inputs(flags.has("--follow"), selection);
		inputs.gather(given);
		if(!inputs.missing().empty()) fail(absentSentence(inputs.missing()));
		if(inputs.files().empty()) return ftReport::noResult(nothingSentence(given, inputs, selection));
		const int exit = digestCheck::ofFiles(digest, inputs.files());
		inputs.writeCaseNotes();
		writeLeftOut(inputs, selection);
		return exit;
	}

	// The manifest names the files itself, so paths beside it may only lead to it: the file, or a folder it is in.
	int checkManifest(const std::string& manifest, const Strings& given) {
		const std::optional<std::string> real = files::resolved(manifest);
		for(const std::string& path : given) {
			if(!real || pathScope::under({path}).covers(*real)) continue;
			fail("check reads its paths from the manifest, which is not in " + shownPath::of(path)
				+ "; give no paths with it");
		}
		return hashManifestCheck::report(manifest);
	}

	int check(const Strings& given, const flagValues& flags) {
		const std::string wanted = flags.text("--check");
		const std::string digest = files::nameOf(wanted);
		if(files::exists(wanted) || digestCheck::algorithmOf(digest).empty()) return checkManifest(wanted, given);
		return checkDigest(digest, given, flags);
	}
}

commands::Made commands::hash() {
	return std::make_unique<hashCommand>();
}

std::string hashCommand::name() const {
	return "hash";
}

std::string hashCommand::summary() const {
	return "md5, sha1 or sha256 of files; --compare groups identical ones";
}

std::string hashCommand::helpText() const {
	return "usage: ft hash [--algorithm md5|sha1|sha256] [--compare] [--follow] [--name <glob>] [--iname <glob>] "
		"[--size +N|-N|N]\n"
		"               [--type f|d|l] [--exclude <glob>] [--all] <path...>\n"
		"       ft hash --check <manifest>\n"
		"       ft hash --check <digest> <path...>|--text <string>\n\n"
		"Prints each file's hash the way sha256sum does (hash, two spaces, path) and notes which files\n"
		"are identical. --compare answers in sentences instead: the groups of identical files with their\n"
		"exact size, the unique files on one line, and how many bytes keeping one of each group frees.\n"
		"A folder means every file under it, .git, node_modules and vendor skipped unless --all; name,\n"
		"iname, size, type and exclude pick the files as ft find picks them. A symlink,\n"
		"given or found, is not hashed but named in a note, as is a pipe, socket or device; --follow hashes\n"
		"the file a link leads to. A path that does not exist gets a MISSING row while the others are hashed,\n"
		"and a file that cannot be read is named in a note with the reason.\n"
		"--check verifies a manifest as sha256sum -c does: lines of HASH  path, HASH *path (the binary\n"
		"marker) or SHA256 (path) = HASH, the algorithm told by the digest's length (md5, sha1, sha256,\n"
		"sha512); one OK, FAILED or MISSING row per line. A relative path is looked for beside the\n"
		"manifest first, then in the caller's folder (base). Given a digest in place of a file, it says\n"
		"whether the paths or the text have it. Exit 2 when a file is FAILED or MISSING, or nothing has the digest.\n\n"
		+ argParser::optionsHelp(spec());
}

Json hashCommand::spec() const {
	const Json params = Json::object({
		{"paths", sharedParams::param("paths", Json::object({{"cli", "positional"}, {"path", true}}))},
		{"text", Json::object({{"type", "string"}, {"cli", "--text"}, {"placeholder", "string"},
			{"description", "A string to hash, no newline added"}})},
		{"check", Json::object({{"type", "string"}, {"cli", "--check"}, {"path", true}, {"placeholder", "manifest"},
			{"terse", true}, {"description", "A checksum file to verify"}})},
		{"algorithm", Json::object({{"type", "string"}, {"cli", "--algorithm"}, {"placeholder", "name"},
			{"description", "md5, sha1 or sha256 (default)"}})},
		{"compare", Json::object({{"type", "boolean"}, {"cli", "--compare"}, {"terse", true},
			{"description", "Group identical files"}})},
		{"follow", Json::object({{"type", "boolean"}, {"cli", "--follow"},
			{"description", "Hash the files links lead to"}})},
	});
	return Json::object({
		{"tool", "hash"},
		{"input", "paths"},
		{"synonyms", Json::object({{"algo", "algorithm"}, {"file", "paths"}, {"path", "paths"}})},
		{"coveredParams", Json::object({{"recursive", sharedParams::alwaysOn(
			"dropped recursive=true: ft_hash always hashes every file below a folder")}})},
		{"data", "hash, path"},
		{"examples", Json::list({Json::object({{"args", Strings{"{dir}/notes.txt", "{dir}/other.txt"}},
			{"expect", "result"}})})},
		{"description", "Hash files (sha256sum, md5sum, cmp), sha256 by default; a folder hashes the files "
			"its filters pick;"
			" compare=true groups identical files, sums wasted bytes; check=\"SUMS\" verifies a checksum file."},
		{"requiredOneOf", Strings{"paths", "check", "text"}},
		{"params", params.with(fileSelection::params("Walk .git, node_modules, vendor"))},
		{"okExits", Json::list({FT_OK, FT_NO_MATCH})},
		{"records", true},
	});
}

int hashCommand::run(const Strings& arguments) {
	const parsedArguments parsed = argParser::parseSpec(spec(), arguments);
	const flagValues& flags = parsed.flags;
	const Strings& given = parsed.positional;
	if(flags.has("--check")) return check(given, flags);
	const std::string algorithm = flags.text("--algorithm", "sha256");
	if(!text::isOneOf(algorithm, {"md5", "sha1", "sha256"})) {
		fail("--algorithm takes md5, sha1 or sha256, not '" + algorithm + "'");
	}
	if(flags.has("--text")) {
		if(!given.empty()) fail("text is hashed on its own; give no paths with it");
		return reportText(flags.text("--text"), algorithm);
	}
	if(given.empty()) fail("usage: ft hash [flags] <path...>");
	return reportFiles(given, flags, algorithm);
}

std::size_t identicalFiles::extraNames() const {
	if(files.size() == 1) return 0;
	std::set<std::pair<dev_t, ino_t>> distinct;
	for(const hashInput* file : files) distinct.insert({file->device, file->inode});
	return files.size() - distinct.size();
}

std::string identicalFiles::hardLinkWords() const {
	const std::size_t extra = extraNames();
	if(extra == 0) return "";
	if(extra == files.size() - 1) return "; hard links, the names of one file";
	Strings linked;
	for(const Strings& names : sharedNames()) {
		linked.push_back(briefList::of(names) + " are hard links, the names of one file");
	}
	return "; of these, " + briefList::of(linked);
}

std::string identicalFiles::copyWords() const {
	if(files.size() < 3 || extraNames() > 0) return "";
	return ", one and " + std::to_string(files.size() - 1) + " copies";
}

std::vector<Strings> identicalFiles::sharedNames() const {
	orderedMap<std::string, Strings> namesByInode;
	for(const hashInput* file : files) {
		const std::string inode = std::to_string(file->device) + ":" + std::to_string(file->inode);
		namesByInode[inode].push_back(shownPath::of(file->path));
	}
	std::vector<Strings> shared = namesByInode.values();
	std::erase_if(shared, [](const Strings& names) { return names.size() < 2; });
	return shared;
}

hashedFiles::hashedFiles(const Inputs& given, const std::string& algorithm) : algorithm(algorithm) {
	std::vector<digestJob> jobs;
	for(const hashInput* file : given) jobs.push_back({file->path, algorithm, file->size});
	const std::vector<fileDigest> digests = fileDigests::of(jobs);
	std::unordered_map<std::string_view, std::size_t> groupByHash;
	for(std::size_t index = 0; index < digests.size(); index++) {
		const auto& [hex, problem] = digests[index];
		if(hex.empty()) {
			unread.add(given[index]->path, problem);
			continue;
		}
		const auto [known, isNew] = groupByHash.emplace(hex, groups.size());
		if(isNew) groups.push_back({hex, {}});
		groups[known->second].files.push_back(given[index]);
		groupOf.push_back(known->second);
		indexOf.emplace(given[index]->path, files.size());
		files.push_back(given[index]);
	}
	if(files.empty()) fail(unread.refusal());
}

std::string hashedFiles::hashOf(const std::string& file) const {
	const auto found = indexOf.find(file);
	if(found == indexOf.end()) return "";
	return hashAt(found->second);
}

std::string hashedFiles::verdict() const {
	const std::string all = std::to_string(files.size());
	if(files.size() == 1) return "1 file: nothing to compare it with";
	if(groups.size() == 1) {
		return "all " + all + " files are identical" + groups[0].copyWords() + " (" + algorithm + " "
			+ shortened(groups[0].hash) + ")";
	}
	if(groups.size() == files.size()) return "all " + all + " files differ";
	const auto isAlone = [](const identicalFiles& group) { return group.files.size() == 1; };
	const auto alone = std::count_if(groups.begin(), groups.end(), isAlone);
	if(alone == 0) return all + " files: each has a copy";
	std::string differ = " differ";
	if(alone == 1) differ = " differs";
	return all + " files: " + std::to_string(count() - alone) + " identical, " + std::to_string(alone) + differ;
}

std::string hashedFiles::duplicateWords() const {
	long long duplicated = 0;
	long long reclaimable = 0;
	bool hasHardLinks = false;
	for(const identicalFiles& group : groups) {
		if(group.files.size() < 2) continue;
		duplicated++;
		reclaimable += group.reclaimable();
		hasHardLinks = hasHardLinks || group.extraNames() > 0;
	}
	if(duplicated == 0) return "; no duplicates";
	const std::string words = "; " + quantity::of(duplicated, "duplicate group", "duplicate groups") + ", "
		+ byteSize::exact(reclaimable) + " reclaimable by keeping one of each";
	if(hasHardLinks) return words + " (hard links take no space of their own)";
	return words;
}

void hashedFiles::list() const {
	for(std::size_t index = 0; index < files.size(); index++) {
		const std::string& path = files[index]->path;
		ftReport::row(hashAt(index) + "  " + named(*files[index]) + "\n", hashAt(index) + "\t" + path + "\n");
		ftReport::file(path);
	}
	for(const identicalFiles& group : groups) {
		if(group.files.size() < 2) continue;
		Strings shown;
		for(const hashInput* file : group.files) shown.push_back(named(*file));
		ftReport::note("identical: " + text::join(" = ", shown) + group.copyWords() + group.hardLinkWords());
	}
}

void hashedFiles::compare() const {
	if(groups.size() < files.size()) {
		std::vector<identicalFiles> ranked = groups;
		std::stable_sort(ranked.begin(), ranked.end(), [](const identicalFiles& left, const identicalFiles& right) {
			return left.reclaimable() > right.reclaimable();
		});
		std::vector<identicalFiles> unique;
		for(const identicalFiles& group : ranked) {
			if(group.files.size() > 1) {
				ftReport::label(groupLine(group) + "\n");
			} else {
				unique.push_back(group);
			}
		}
		if(!unique.empty()) ftReport::label(uniqueLine(unique) + "\n");
	}
	for(std::size_t index = 0; index < files.size(); index++) {
		ftReport::row("", hashAt(index) + "\t" + files[index]->path + "\n");
		ftReport::file(files[index]->path);
	}
}

// "this one differs: d.txt (sha256 0f1e…, 6 bytes)", or "these 40 are unique: a, b, ..." for several.
std::string hashedFiles::uniqueLine(const std::vector<identicalFiles>& unique) const {
	if(unique.size() == 1) return groupLine(unique[0]);
	Strings shown;
	for(const identicalFiles& group : unique) shown.push_back(named(*group.files[0]));
	return "these " + std::to_string(unique.size()) + " are unique: " + briefList::of(shown);
}

std::string hashedFiles::groupLine(const identicalFiles& group) const {
	Strings shown;
	for(const hashInput* file : group.files) shown.push_back(named(*file));
	const std::string size = byteSize::exactWithin(group.files[0]->size);
	const std::string detail = "(" + algorithm + " " + shortened(group.hash) + ", " + size + ")";
	if(shown.size() == 1) return "this one differs: " + shown[0] + " " + detail;
	return "these " + std::to_string(shown.size()) + " are identical" + group.copyWords() + " " + detail + ": "
		+ text::join(", ", shown)
		+ group.hardLinkWords();
}

fileAliases::fileAliases(const std::vector<hashInput>& files) {
	// Names of one file share its inode, so only names that do are resolved.
	std::map<std::pair<dev_t, ino_t>, int> sharing;
	for(const hashInput& file : files) sharing[{file.device, file.inode}]++;
	orderedMap<std::string, Inputs> byTarget;
	for(const hashInput& file : files) {
		if(sharing[{file.device, file.inode}] > 1) byTarget[files::resolved(file.path).value_or("")].push_back(&file);
	}
	for(const auto& [target, names] : byTarget) {
		auto hashed = std::find_if_not(names.begin(), names.end(), [](const hashInput* name) { return name->isLink; });
		if(hashed == names.end()) hashed = names.begin();
		for(const hashInput* name : names) {
			if(name->path != (*hashed)->path) hashedNames[name->path] = (*hashed)->path;
		}
	}
}

Inputs fileAliases::without(const std::vector<hashInput>& files) const {
	Inputs hashed;
	for(const hashInput& file : files) {
		if(!hashedNames.has(file.path)) hashed.push_back(&file);
	}
	return hashed;
}

std::string fileAliases::words() const {
	if(hashedNames.empty()) return "";
	Strings parts;
	for(const auto& [alias, hashed] : hashedNames) {
		parts.push_back(shownPath::of(alias) + " is an alias of " + shownPath::of(hashed));
	}
	return "; " + briefList::of(parts);
}

void fileAliases::list(const hashedFiles& hashed) const {
	for(const auto& [alias, name] : hashedNames) {
		const std::string hash = hashed.hashOf(name);
		if(hash.empty()) continue;
		ftReport::row(hash + "  " + shownPath::of(alias) + " (alias of " + shownPath::of(name) + ")\n",
			hash + "\t" + alias + "\n");
		ftReport::file(alias);
	}
}
