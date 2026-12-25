#include "callAdvisor.h"
#include "callCancel.h"
#include "files.h"
#include "ftProgram.h"
#include "givenValue.h"
#include "orderedMap.h"
#include "toolMentions.h"

#include <algorithm>
#include <iterator>
#include <set>
#include <sys/stat.h>

namespace {
	const Strings FOLDER_LISTERS = {"ft_ls", "ft_find", "ft_stat", "ft_du"};
	// The walk of a folder for its file names stops at this many files, or folders read.
	constexpr std::size_t MOST_FILES = 2000;
	constexpr std::size_t MOST_FOLDERS = 200;
	// Two collections are taken for two versions of one when this many names, and at least half of the smaller one's,
	// appear in both.
	constexpr std::size_t LEAST_SHARED = 2;
	// The collections kept to pair later listings with.
	constexpr std::size_t KEPT = 20;

	enum class collection { folder, archive };
	using collections = orderedMap<std::string, collection>;

	// Whether one path is the other or lies inside it: a folder and its own subfolder are not two versions.
	bool isNested(const std::string& first, const std::string& second) {
		return files::isAtOrInside(first, second) || files::isInside(second, first);
	}

	void addArchives(collections& listed, const Json& arguments) {
		if(arguments["action"] != Json("list")) return;
		for(const std::string& path : calledWith::resolved(givenValue::list(arguments["archive"]), arguments)) {
			const std::string real = files::resolved(path).value_or("");
			if(files::isFile(real)) listed[real] = collection::archive;
		}
	}

	void addFolders(collections& listed, const Json& arguments) {
		Json::List named;
		for(const char* list : {"paths", "files", "file"}) {
			for(const Json& path : givenValue::list(arguments[list])) named.push_back(path);
		}
		for(const std::string& path : calledWith::resolved(named, arguments)) {
			const std::string real = files::resolved(path).value_or("");
			if(files::isFolder(real)) listed[real] = collection::folder;
		}
	}

	// Each folder or archive a listing names, by real path.
	collections collectionsIn(const std::string& tool, const Json& arguments) {
		collections listed;
		for(const calledWith::call& call : calledWith::calls(tool, arguments)) {
			if(call.tool == "ft_archive") addArchives(listed, call.arguments);
			// ft_diff is what compares two folders.
			if(toolMentions::isHidden("diff")) continue;
			if(text::isOneOf(call.tool, FOLDER_LISTERS)) addFolders(listed, call.arguments);
		}
		return listed;
	}

	mode_t kindOf(const files::entry& entry, const std::string& path) {
		if(entry.kindBits != 0) return entry.kindBits;
		if(files::isLink(path)) return S_IFLNK;
		if(files::isFolder(path)) return S_IFDIR;
		return S_IFREG;
	}

	// The files under the folder by their paths inside it, sorted; .git and symlinks left out.
	Strings relativeFiles(const std::string& folder) {
		Strings found;
		Strings pending = {""};
		for(std::size_t read = 0; !pending.empty() && read < MOST_FOLDERS && found.size() < MOST_FILES; read++) {
			const std::string inside = pending.back();
			pending.pop_back();
			for(const files::entry& entry : files::entries(folder + "/" + inside).value_or(std::vector<files::entry>())) {
				const std::string name = inside + entry.name;
				const mode_t kind = kindOf(entry, folder + "/" + name);
				if(entry.name == ".git" || kind == S_IFLNK) continue;
				if(kind == S_IFDIR) {
					pending.push_back(name + "/");
				} else {
					found.push_back(name);
				}
			}
		}
		std::ranges::sort(found);
		return found;
	}

	// The members of an archive by name, sorted, less the one top folder all lie in: app-1.4/ and app-1.5/ hold two
	// versions of the same files.
	Strings memberNames(const std::string& archive) {
		const Strings listing = {"archive", "--limit", std::to_string(MOST_FILES), "--", "list", archive};
		const Json record = ftProgram::recorded(listing, "").record;
		// A listing stopped with the call says nothing of the archive, so it is not remembered as its names.
		callCancel::stopIfAsked();
		Strings names;
		for(const std::string& row : text::split("\n", record["data"].text())) {
			const std::string name = row.substr(0, row.find('\t'));
			if(!name.empty() && !name.ends_with('/')) names.push_back(name);
		}
		if(names.empty()) return names;
		const std::string top = names[0].substr(0, names[0].find('/') + 1);
		const bool isUnderOne = std::ranges::all_of(names, [&](const std::string& name) { return name.starts_with(top); });
		if(isUnderOne) {
			for(std::string& name : names) name.erase(0, top.size());
		}
		std::ranges::sort(names);
		return names;
	}

	// How many file names two collections share, or 0 when too few are shared for them to be two versions.
	std::size_t sharedNames(const Strings& first, const Strings& second) {
		Strings both;
		std::ranges::set_intersection(first, second, std::back_inserter(both));
		const std::size_t shared = both.size();
		if(shared < LEAST_SHARED || shared * 2 < std::min(first.size(), second.size())) return 0;
		return shared;
	}

	std::string archivesNote(const std::string& first, const std::string& second) {
		return first + " and " + second + " are both listed in this session; a listing's sizes can match "
			"for a member whose bytes changed: ft_archive action=\"compare\" archive=\"" + first + "\" against=\"" + second
			+ "\" names every member whose bytes, mode or link differ";
	}

	std::string foldersNote(const std::string& first, const std::string& second, std::size_t shared) {
		return first + " and " + second + ", both listed in this session, hold " + std::to_string(shared)
			+ " files under the same names; sizes and modified times in two listings can match for a file whose bytes changed: "
			"ft_diff file=\"" + first + "\" against=\""
			+ second + "\" compares the two folders file by file by their bytes";
	}

	// Two folders, or two archives, listed in one session are most often being compared, and a listing compares them
	// only by size and time: a file rewritten at the same length, its time set back, looks the same in both. Once a
	// session has listed two such collections, the reply names the call that compares their bytes. Measured: three runs
	// set two listings side by side by size and missed a file changed at the same length (a folder copied aside before a
	// script ran; two release archives).
	class listedPairs : public callAdvisor {
	public:
		Strings notesFor(const std::string& tool, const Json& arguments) override {
			Strings notes;
			collections earlier = listed;
			for(const auto& [path, kind] : collectionsIn(tool, arguments)) {
				namesIn.erase(path);
				for(const auto& [other, otherKind] : earlier) {
					if(otherKind != kind || isNested(path, other)) continue;
					const std::string note = pairNote(other, path, kind);
					if(!note.empty()) notes.push_back(note);
				}
				earlier[path] = kind;
			}
			return notes;
		}

		void remember(const std::string& tool, const Json& arguments) override {
			for(const auto& [path, kind] : collectionsIn(tool, arguments)) {
				listed.erase(path);
				listed[path] = kind;
			}
			while(listed.size() > KEPT) listed.erase(std::string(listed.front().first));
			std::erase_if(namesIn, [&](const auto& folder) { return !listed.has(folder.first); });
		}

	private:
		// Each collection listed so far, the newest last.
		collections listed;
		// The files each held when last compared, so a listing reads again only what it names.
		std::unordered_map<std::string, Strings> namesIn;
		// The kinds a pair was named of: the note names the call that compares any two.
		std::set<collection> told;

		const Strings& namesOf(const std::string& path, collection kind) {
			const auto held = namesIn.find(path);
			if(held != namesIn.end()) return held->second;
			if(kind == collection::archive) return namesIn[path] = memberNames(path);
			return namesIn[path] = relativeFiles(path);
		}

		// '' once a pair of the kind was named, and for two that hold too little in common to be two versions of one.
		std::string pairNote(const std::string& first, const std::string& second, collection kind) {
			if(told.contains(kind)) return "";
			const Strings names = namesOf(first, kind);
			const std::size_t shared = sharedNames(names, namesOf(second, kind));
			if(shared == 0) return "";
			told.insert(kind);
			if(kind == collection::archive) return archivesNote(first, second);
			return foldersNote(first, second, shared);
		}
	};
}

callAdvisors::Made callAdvisors::listedPairs() {
	return std::make_unique<::listedPairs>();
}
