#include "replacementFile.h"

#include "files.h"
#include "sparseCopy.h"

replacementFile::replacementFile(const std::string& target, standingFile standing)
	: target(target), standing(standing), file(".ft-", files::folderOf(target)) {}

bool replacementFile::append(std::string_view bytes) const {
	return files::append(path(), bytes);
}

bool replacementFile::append(byteStream& content) const {
	while(true) {
		const std::string_view bytes = content.chunk();
		if(bytes.empty()) return content.isSound();
		if(!append(bytes)) return false;
	}
}

bool replacementFile::copyFrom(const std::string& source) const {
	const std::optional<struct stat> status = files::status(source);
	// A filesystem that cannot tell its holes gets the plain copy.
	if(status && sparseCopy::applies(*status) && sparseCopy::make(source, path())) return true;
	return files::copy(source, path());
}

bool replacementFile::install(mode_t mode) {
	return files::setMode(path(), allowed(mode)) && takePlace();
}

bool replacementFile::installLink(const std::string& leadingTo) {
	return files::removeFile(path()) && files::makeLink(leadingTo, path()) && takePlace();
}

mode_t replacementFile::allowed(mode_t mode) const {
	const std::optional<struct stat> replaced = files::status(target);
	const std::optional<struct stat> own = files::status(path());
	if(replaced && own) {
		if(own->st_uid != replaced->st_uid) mode &= ~static_cast<mode_t>(S_ISUID);
		if(own->st_gid != replaced->st_gid) mode &= ~static_cast<mode_t>(S_ISGID);
	}
	return mode;
}

bool replacementFile::takePlace() {
	if(standing == standingFile::refused) {
		if(!freePlace::take(path(), target)) return false;
	} else if(!files::rename(path(), target)) {
		return false;
	}
	file.forget();
	return true;
}
