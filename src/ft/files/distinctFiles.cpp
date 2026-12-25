#include "distinctFiles.h"

#include "wording.h"

#include <set>

void distinctFiles::add(const struct stat& status) {
	names++;
	if(status.st_nlink > 1) {
		const long long namesMet = ++seen[{status.st_dev, status.st_ino}];
		if(namesMet > 1) return;
	}
	byteCount += static_cast<long long>(status.st_size);
	distinct++;
}

std::string distinctFiles::label() const {
	if(!sharesNames()) return quantity::readable(names, "file", "files");
	return regularLabel();
}

std::string distinctFiles::regularLabel() const {
	const std::string regular = quantity::readable(distinct, "regular file", "regular files");
	if(!sharesNames()) return regular;
	long long sharing = 0;
	std::set<long long> nameCounts;
	for(const auto& [inode, count] : seen) {
		if(count < 2) continue;
		sharing++;
		nameCounts.insert(count);
	}
	std::string several = "several names";
	if(nameCounts.size() == 1) several = std::to_string(*nameCounts.begin()) + " names";
	return regular + " (" + quantity::readable(names, "name", "names")
		+ ": " + quantity::of(sharing, "file has", "files have") + " " + several + ")";
}
