#include "callAdvisor.h"
#include "files.h"
#include "fileTree.h"
#include "givenValue.h"
#include "numberedEnding.h"
#include "orderedMap.h"
#include "wording.h"

#include <algorithm>

namespace {
	// More files left than this are a pile the session is still working through, or never meant to empty.
	constexpr std::size_t MOST_LEFT = 3;

	using filesByFolder = orderedMap<std::string, Strings>;

	Json::List namedIn(const calledWith::call& call) {
		Json::List named;
		for(const char* list : {"paths", "files", "file", "from"}) {
			for(const Json& path : givenValue::list(call.arguments[list])) named.push_back(path);
		}
		for(const Json& move : givenValue::list(call.arguments["moves"])) named.push_back(move["from"]);
		return named;
	}

	// A move or delete by rule names what it left in its own answer.
	bool takesByName(const calledWith::call& call) {
		if(call.tool != "ft_mv" && call.tool != "ft_rm") return false;
		return call.arguments["name"].isNull() && call.arguments["regex"].isNull();
	}

	// The paths a call names to move or delete that are there now.
	Strings namedAndThere(const std::string& tool, const Json& arguments) {
		Strings there;
		for(const calledWith::call& call : calledWith::calls(tool, arguments)) {
			if(!takesByName(call)) continue;
			for(const std::string& path : calledWith::resolved(namedIn(call), call.arguments)) {
				if(fileTree::occupied(path)) there.push_back(path);
			}
		}
		return there;
	}

	Strings filesEndingLike(const std::string& ending, const std::string& folder) {
		Strings names;
		for(const files::entry& entry : files::entries(folder).value_or(std::vector<files::entry>())) {
			if(numberedEnding::isOn(entry.name, ending) && files::isFile(folder + "/" + entry.name)) names.push_back(entry.name);
		}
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
			thereBefore = namedAndThere(tool, arguments);
		}

		Strings notesFor(const std::string&, const Json&) override {
			Strings notes;
			for(const auto& [folder, paths] : takenNow()) {
				Strings all = taken[folder];
				all.insert(all.end(), paths.begin(), paths.end());
				const std::string odd = numberedEnding::oddOneOf(all);
				if(!odd.empty()) std::erase(all, odd);
				const std::string ending = numberedEnding::of(all);
				if(ending.empty()) continue;
				Strings left = filesEndingLike(ending, folder);
				if(left.size() > MOST_LEFT) left.clear();
				const std::string words = noteOf(folder, std::to_string(all.size()) + " files", ending, files::nameOf(odd), left);
				if(!words.empty()) notes.push_back(words);
			}
			return notes;
		}

		void remember(const std::string&, const Json&) override {
			for(const auto& [folder, paths] : takenNow()) {
				taken[folder].insert(taken[folder].end(), paths.begin(), paths.end());
			}
		}

		bool leads() const override { return true; }
		bool reopens() const override { return true; }

	private:
		filesByFolder taken;
		Strings thereBefore;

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
}

callAdvisors::Made callAdvisors::leftBehind() {
	return std::make_unique<::leftBehind>();
}
