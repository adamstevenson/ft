#include "atomicFile.h"

#include "fail.h"
#include "files.h"
#include "replacedFile.h"
#include "replacementFile.h"

namespace {
	void requireMade(const replacementFile& file, const filePlace& place) {
		if(!file.path().empty()) return;
		fail("cannot create a temp file next to " + place.shown() + ": " + files::lastProblem());
	}

	std::string install(replacementFile& file, const filePlace& place, mode_t mode) {
		const replacedFile target(place.path, place.name);
		if(!target.giveWayTo(file, mode)) fail("cannot replace: " + place.shown() + ": " + files::lastProblem());
		return target.ownerNote();
	}
}

std::string atomicFile::write(const filePlace& place, std::string_view content, mode_t mode) {
	replacementFile file(place.path);
	requireMade(file, place);
	if(!file.append(content)) fail("cannot write: " + place.shown() + ": " + files::lastProblem());
	return install(file, place, mode);
}

std::string atomicFile::copy(const std::string& source, const filePlace& place, mode_t mode) {
	replacementFile file(place.path);
	requireMade(file, place);
	if(!file.copyFrom(source)) fail("cannot copy to " + place.shown() + ": " + files::lastProblem());
	return install(file, place, mode);
}

std::string atomicFile::fromStream(const filePlace& place, byteStream& content, mode_t mode) {
	replacementFile file(place.path);
	requireMade(file, place);
	const bool isWritten = file.append(content);
	if(!content.isSound()) fail("cannot read all of " + place.shown() + " in the archive: " + files::lastProblem());
	if(!isWritten) fail("cannot write: " + place.shown() + ": " + files::lastProblem());
	return install(file, place, mode);
}
