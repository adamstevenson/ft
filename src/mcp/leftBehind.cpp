#include "callAdvisor.h"
#include "files.h"
#include "fileTree.h"
#include "givenPath.h"
#include "givenValue.h"
#include "numberedEnding.h"
#include "orderedMap.h"
#include "wording.h"

#include <algorithm>

namespace {
	// More files left than this are a pile the session is still working through, or never meant to empty.
	constexpr std::size_t MOST_LEFT = 3;

	using filesByFolder = orderedMap<std::string, Strings>;

	// Whether a move to this place gives the path another name in the folder it is in. A folder takes a path in.
	bool isRenamedInPlace(const std::string& path, const Json& to, const Json& arguments) {
		const Strings places = calledWith::resolved(Json::List{to}, arguments);
		if(places.empty() || files::isFolder(places[0])) return false;
		const auto folderOf = [](const std::string& place) {
			return files::folderOf(fileTree::located(givenPath::tidy(place)));
		};
		return folderOf(places[0]) == folderOf(path);
	}

	// The paths a call names to go out of the folder they are in.
	Strings takenBy(const calledWith::call& call) {
		const Json& arguments = call.arguments;
		Json::List named;
		for(const char* list : {"paths", "files", "file", "from"}) {
			for(const Json& path : givenValue::list(arguments[list])) named.push_back(path);
		}
		Strings paths = calledWith::resolved(named, arguments);
		std::erase_if(paths, [&](const std::string& path) { return isRenamedInPlace(path, arguments["to"], arguments); });
		for(const Json& move : givenValue::list(arguments["moves"])) {
			for(const std::string& path : calledWith::resolved(Json::List{move["from"]}, arguments)) {
				if(!isRenamedInPlace(path, move["to"], arguments)) paths.push_back(path);
			}
		}
		return paths;
	}

	// A move or delete by rule names what it left in its own answer.
	bool takesByName(const calledWith::call& call) {
		if(call.tool != "ft_mv" && call.tool != "ft_rm") return false;
		return call.arguments["name"].isNull() && call.arguments["regex"].isNull();
	}

	// The paths a call names to move away or delete that are there now.
	Strings namedAndThere(const std::string& tool, const Json& arguments) {
		Strings there;
		for(const calledWith::call& call : calledWith::calls(tool, arguments)) {
			if(!takesByName(call)) continue;
			for(const std::string& path : takenBy(call)) {
				if(fileTree::occupied(path)) there.push_back(path);
			}
		}
		return there;
	}

	// None when they are more than MOST_LEFT.
	Strings filesEndingLike(const std::string& ending, const std::string& folder) {
		Strings names;
		for(const files::entry& entry : files::entries(folder).value_or(std::vector<files::entry>())) {
			if(names.size() > MOST_LEFT) return {};
			if(numberedEnding::isOn(entry.name, ending) && files::isFile(folder + "/" + entry.name)) names.push_back(entry.name);
		}
		if(names.size() > MOST_LEFT) return {};
		std::ranges::sort(names);
		return names;
	}

	// Files moved or deleted by name were picked by eye from a listing, and a look-alike is read past: once two taken out
	// of one folder end in the same date shape, the reply names the few left there that end so too. Measured: Haiku 5.5
	// moved invoice-2026-03-14.csv and four more by name and left invoice 2026-01-22.csv. Haiku 4.5 left it too, and took
	// 2026-04-01-totals.csv, so one file taken that ends unlike the others is named as well. Told of both in two notes, it
	// put the one back and passed over the other, so they share a note.
	class leftBehind : public callAdvisor {
	public:
		// A step refused inside a pipe leaves its names in the call, and a name that never was there is gone as well.
		void beforeCall(const std::string& tool, const Json& arguments) override {
			// Emptied first, so that a call whose paths cannot be read is not judged by those of the call before it.
			thereBefore.clear();
			thereBefore = namedAndThere(tool, arguments);
		}

		Strings notesFor(const std::string&, const Json&) override {
			Strings notes;
			for(const auto& [folder, paths] : takenNow()) {
				Strings all = stillTaken(folder, paths);
				const std::string odd = numberedEnding::oddOneOf(all);
				if(!odd.empty()) std::erase(all, odd);
				const std::string ending = numberedEnding::of(all);
				if(ending.empty()) continue;
				const Strings left = filesEndingLike(ending, folder);
				const std::string words = noteOf(folder, std::to_string(all.size()) + " files", ending, files::nameOf(odd), left);
				if(!words.empty()) notes.push_back(words);
			}
			return notes;
		}

		void remember(const std::string&, const Json&) override {
			for(const auto& [folder, paths] : takenNow()) {
				taken[folder] = stillTaken(folder, paths);
			}
		}

		bool leads() const override { return true; }
		bool reopens() const override { return true; }

	private:
		filesByFolder taken;
		// Of the call this thread answers: other calls may be answered between its beginning and its notes.
		static thread_local Strings thereBefore;

		// What was taken out of the folder before and with these, each once, less what is back in its place.
		Strings stillTaken(const std::string& folder, const Strings& paths) {
			Strings all = taken[folder];
			givenValue::append(all, paths);
			std::erase_if(all, fileTree::occupied);
			return givenValue::distinct(all);
		}

		// '' when no file taken ends unlike the others and none like them is left.
		static std::string noteOf(const std::string& folder, const std::string& others, const std::string& ending,
			const std::string& odd, const Strings& left) {
			const std::string leftFirst = "still in " + folder + "/ though ending like the " + others
				+ " taken out of it by name (" + ending + ", 9 for any digit): " + briefList::of(left);
			if(odd.empty() && left.empty()) return "";
			if(odd.empty()) return leftFirst + "; if the task means these too, they are still to do";
			const std::string oddOne = odd + " was taken out of " + folder + "/ by name with " + others
				+ " that end in " + ending + " (9 for any digit), and it does not";
			if(left.empty()) return oddOne + "; if the task goes by that ending, it belongs back there";
			return oddOne + ", while " + briefList::of(left) + ", still there, ends so; if the task goes by that "
				"ending, both are to do: put " + odd + " back, and take " + briefList::of(left) + " too";
		}

		// What the call just answered took away, by the folder it was in.
		filesByFolder takenNow() const {
			filesByFolder gone;
			for(const std::string& path : thereBefore) {
				if(!fileTree::occupied(path)) gone[files::folderOf(path)].push_back(path);
			}
			return gone;
		}
	};

	thread_local Strings leftBehind::thereBefore;
}

callAdvisors::Made callAdvisors::leftBehind() {
	return std::make_unique<::leftBehind>();
}
