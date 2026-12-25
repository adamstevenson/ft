#include "gitStates.h"

#include "files.h"
#include "fileTree.h"
#include "gitChange.h"
#include "gitQuery.h"
#include "text.h"

namespace {
	// The changes of a tracked file. An A there marks a file whose content is still to be added, which counts as staged.
	constexpr std::string_view WORKING_TREE_LETTERS = "MDTRC";

	// A .git above the folder, looked for before git is run, so a listing outside a repository costs
	// no process.
	bool isInRepository(const std::string& folder) {
		std::string current = files::resolved(folder).value_or("");
		while(!current.empty()) {
			if(files::exists(current + "/.git")) return true;
			const std::string parent = files::folderOf(current);
			if(parent == current) return false;
			current = parent;
		}
		return false;
	}

	// Of the two letters git gives, the first is the staged change, the second the one in the working tree.
	std::string stateWord(const std::string& code) {
		if(code == "??") return "untracked";
		if(code == "!!") return "ignored";
		if(!gitChange::conflict(code).empty()) return "conflicted";
		if(WORKING_TREE_LETTERS.find(code[1]) == text::npos) return "staged";
		const std::string unstaged = gitChange::word(code[1]);
		if(code[0] != ' ') return "staged, then " + unstaged;
		return unstaged;
	}

	bool namesOriginal(std::string_view code) {
		return code.find_first_of("RC") != text::npos;
	}

	// Porcelain v1 entries, NUL-separated: "XY path", a rename's original path in the field after it.
	std::unordered_map<std::string, std::string> parsedStates(const std::string& output) {
		std::unordered_map<std::string, std::string> states;
		bool isOriginalPath = false;
		for(const std::string& field : text::split(std::string_view("\0", 1), output)) {
			if(isOriginalPath || field.size() < 4) {
				isOriginalPath = false;
				continue;
			}
			const std::string code = field.substr(0, 2);
			states[field.substr(3)] = stateWord(code);
			isOriginalPath = namesOriginal(code);
		}
		return states;
	}
}

gitStates gitStates::under(const std::string& folder) {
	gitStates git;
	if(!isInRepository(folder)) return git;
	const std::optional<std::string> root = gitQuery::rootOf(folder);
	if(!root) return git;
	const process::result status = gitQuery::in(folder, {"status", "--porcelain=v1", "-z", "--ignored", "--", "."});
	if(status.exit != 0) return git;
	git.root = *root;
	git.states = parsedStates(status.output);
	git.countChanges();
	return git;
}

std::string gitStates::of(const std::string& path) const {
	if(!knows()) return "";
	const std::string place = relative(path);
	Strings places = {place, place + "/"};
	for(std::size_t slash = place.find('/'); slash != text::npos;
		slash = place.find('/', slash + 1)) places.push_back(place.substr(0, slash + 1));
	for(const std::string& reported : places) {
		const auto found = states.find(reported);
		if(found != states.end()) return found->second;
	}
	return "";
}

void gitStates::countChanges() {
	for(const auto& [path, state] : states) {
		if(state == "ignored") continue;
		changesUnder[""]++;
		// A folder git reports whole ends in a /, and is one change of the folders above it.
		const std::string changed = text::trimRight(path, "/");
		for(std::size_t slash = changed.find('/'); slash != text::npos; slash = changed.find('/', slash + 1)) {
			changesUnder[changed.substr(0, slash)]++;
		}
	}
}

long long gitStates::changedInside(const std::string& folder) const {
	const auto found = changesUnder.find(relative(folder));
	if(found == changesUnder.end()) return 0;
	return found->second;
}

std::string gitStates::relative(const std::string& path) const {
	const std::string located = fileTree::located(path);
	if(located == root) return "";
	const std::string inside = files::below(root, located);
	if(inside.empty()) return located;
	return inside;
}
