#include "specialFiles.h"

#include "pathKind.h"
#include "wording.h"

void specialFiles::add(const struct stat& status) {
	countByKind[pathKind::word(status)]++;
}

std::string specialFiles::clause() const {
	std::string words;
	for(const auto& [kind, count] : countByKind) words += ", " + quantity::readable(count, kind, kind + "s");
	return words;
}
