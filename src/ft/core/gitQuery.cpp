#include "gitQuery.h"

#include "files.h"

namespace {
	const std::string EMPTY_VARIABLE = "FT_GIT_EMPTY";
	// The settings that lie in the repository itself, not in the files of the user or the system.
	const Strings REPOSITORY_SCOPES = {"local", "worktree"};
	// git's exit code when no setting has the name asked for.
	constexpr int NONE_SET = 1;

	// Objects missing from a partial clone are not fetched, as the repository names the program that would do it.
	// Versions of git that do not know GIT_NO_LAZY_FETCH find no transport allowed.
	process::result runGit(const std::string& folder, const Strings& options, const Strings& arguments) {
		Strings command = {"env", "GIT_NO_LAZY_FETCH=1", "GIT_ALLOW_PROTOCOL=none", EMPTY_VARIABLE + "=",
			"git", "--no-optional-locks", "-c", "core.fsmonitor=false", "-c", "log.showSignature=false",
			"-c", "safe.bareRepository=explicit"};
		command.insert(command.end(), options.begin(), options.end());
		command.insert(command.end(), {"-C", folder});
		command.insert(command.end(), arguments.begin(), arguments.end());
		return process::run({.command = command});
	}

	// The options that empty each filter setting listed as "scope NUL name NUL" when it is the repository's own. The
	// value comes from a variable, as a filter's name may hold the = that ends the name in -c name=value.
	Strings withoutFilters(const std::string& listed) {
		Strings options;
		const Strings parts = text::split(std::string_view("\0", 1), listed);
		const std::size_t count = parts.size();
		for(std::size_t scope = 0; scope + 1 < count; scope += 2) {
			if(!text::isOneOf(parts[scope], REPOSITORY_SCOPES)) continue;
			options.push_back("--config-env=" + parts[scope + 1] + "=" + EMPTY_VARIABLE);
		}
		return options;
	}

	// A status puts each file whose time has changed through its filter to compare it. A submodule has settings of its
	// own that are not listed here, so git is kept from comparing the files in one.
	process::result statusIn(const std::string& folder, Strings arguments) {
		const process::result filters = runGit(folder, {},
			{"config", "--show-scope", "--name-only", "-z", "--get-regexp", "^filter\\."});
		if(filters.exit != 0 && filters.exit != NONE_SET) return filters;
		arguments.insert(arguments.begin() + 1, {"--ignore-submodules=dirty", "--untracked-files=normal"});
		return runGit(folder, withoutFilters(filters.output), arguments);
	}
}

process::result gitQuery::in(const std::string& folder, const Strings& arguments) {
	if(arguments[0] == "status") return statusIn(folder, arguments);
	return runGit(folder, {}, arguments);
}

std::optional<std::string> gitQuery::rootOf(const std::string& folder) {
	const process::result found = in(folder, {"rev-parse", "--show-toplevel"});
	if(found.exit != 0) {
		files::setProblem(text::split("\n", text::trim(found.errors))[0]);
		return std::nullopt;
	}
	// Only the newline that git adds, as the folder's name may itself end in a blank.
	std::string root = found.output;
	if(root.ends_with('\n')) root.pop_back();
	return root;
}
