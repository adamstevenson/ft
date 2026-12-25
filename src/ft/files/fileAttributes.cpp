#include "fileAttributes.h"

#include "files.h"
#include "pathKind.h"
#include "procTable.h"
#include "text.h"

#include <grp.h>

namespace {
	constexpr std::string_view PERMISSION_LETTERS = "rwxrwxrwx";

	// setuid, setgid and sticky: the execute place each shows in, its letter, and the letter when execute is off.
	struct specialBit {
		mode_t bit;
		std::size_t place;
		char letter;
		char withoutExecute;
	};
	constexpr specialBit SPECIAL_BITS[] = {{S_ISUID, 2, 's', 'S'}, {S_ISGID, 5, 's', 'S'}, {S_ISVTX, 8, 't', 'T'}};
}

std::string fileAttributes::columns(const std::string& path) {
	std::optional<struct stat> status = files::status(path);
	if(!status) status = files::linkStatus(path);
	if(!status) return "";
	std::string access = "not writable";
	if(files::isWritable(path)) access = "writable";
	return permissions(status->st_mode) + "  " + userName(status->st_uid) + ":" + groupName(status->st_gid)
		+ "  " + text::padRight(access, 12);
}

std::string fileAttributes::permissions(mode_t mode) {
	std::string letters(PERMISSION_LETTERS);
	for(std::size_t place = 0; place < PERMISSION_LETTERS.size(); place++) {
		if((mode & (static_cast<mode_t>(S_IRUSR) >> place)) == 0) letters[place] = '-';
	}
	for(const specialBit& special : SPECIAL_BITS) {
		if((mode & special.bit) == 0) continue;
		if(letters[special.place] == '-') {
			letters[special.place] = special.withoutExecute;
		} else {
			letters[special.place] = special.letter;
		}
	}
	return letters + text::format(" %03o", static_cast<unsigned>(mode & pathKind::MODE_BITS));
}

std::string fileAttributes::userName(uid_t uid) {
	return procTable::accountOf(uid).value_or(std::to_string(uid));
}

std::string fileAttributes::groupName(gid_t gid) {
	const group* found = ::getgrgid(gid);
	if(found == nullptr) return std::to_string(gid);
	return found->gr_name;
}
