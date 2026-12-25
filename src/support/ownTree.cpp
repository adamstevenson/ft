#include "ownTree.h"

#include "files.h"

#include <filesystem>
#include <system_error>

bool ownTree::remove(const std::string& folder) {
	namespace disk = std::filesystem;
	std::error_code problem;
	disk::remove_all(folder, problem);
	if(!problem) return true;
	const auto options = disk::directory_options::skip_permission_denied;
	disk::permissions(folder, disk::perms::owner_all, disk::perm_options::add, problem);
	disk::recursive_directory_iterator entry(folder, options, problem);
	for(; entry != disk::recursive_directory_iterator(); entry.increment(problem)) {
		if(entry->is_symlink(problem) || !entry->is_directory(problem)) continue;
		disk::permissions(entry->path(), disk::perms::owner_all, disk::perm_options::add, problem);
	}
	disk::remove_all(folder, problem);
	if(problem) files::setProblem(problem.message());
	return !problem;
}
