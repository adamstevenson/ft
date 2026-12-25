#pragma once
#include "process.h"

// A question ft asks git on its own account, about a folder the caller only wanted listed or compared.
class gitQuery {
public:
	// git run in the folder with these arguments. A repository's own config may name programs for git to start: a file
	// monitor, filters for its files, a check of signatures, a transport that fetches missing objects. None of them is
	// started, a bare repository hidden among another's files is not read, and nothing is written to the index.
	// A status names untracked files whatever the config says of them.
	// A status then compares the raw content of a file that only a filter of the repository's own config converts, and
	// names a submodule when its commit has moved, not when files in it have changed. Filters of the user's own config,
	// as git lfs install sets them, still run. diff and show with a patch start programs that are not turned off here.
	static process::result in(const std::string& folder, const Strings& arguments);
	// The top folder of the working tree the folder is in; nothing outside one, and for one git refuses to read, with
	// git's reason in files::lastProblem().
	static std::optional<std::string> rootOf(const std::string& folder);
};
