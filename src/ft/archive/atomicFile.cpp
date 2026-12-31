#include "atomicFile.h"

#include "fail.h"
#include "files.h"
#include "replacedFile.h"
#include "replacementFile.h"

#include <cerrno>

namespace {
	void requireMade(const replacementFile& file, const filePlace& place) {
		if(!file.path().empty()) return;
		fail("cannot create a temp file next to " + place.shown() + ": " + files::lastProblem());
	}

	// To be called right after the rename failed, while errno is its own.
	void refuseAppeared(const filePlace& place, standingFile standing) {
		if(errno != EEXIST || standing != standingFile::refused) return;
		fail(place.shown() + " appeared since the check and is kept (pass force to replace it)");
	}

	std::string install(replacementFile& file, const filePlace& place, mode_t mode, standingFile standing) {
		const replacedFile target(place.path, place.name);
		if(!target.giveWayTo(file, mode)) {
			refuseAppeared(place, standing);
			fail("cannot replace: " + place.shown() + ": " + files::lastProblem());
		}
		return target.ownerNote();
	}
}

std::string atomicFile::write(const filePlace& place, std::string_view content, mode_t mode) {
	replacementFile file(place.path);
	requireMade(file, place);
	if(!file.append(content)) fail("cannot write: " + place.shown() + ": " + files::lastProblem());
	return install(file, place, mode, standingFile::replaced);
}

std::string atomicFile::copy(const std::string& source, const filePlace& place, mode_t mode, standingFile standing) {
	replacementFile file(place.path, standing);
	requireMade(file, place);
	if(!file.copyFrom(source)) fail("cannot copy to " + place.shown() + ": " + files::lastProblem());
	return install(file, place, mode, standing);
}

std::string atomicFile::fromStream(const filePlace& place, byteStream& content, mode_t mode, standingFile standing) {
	replacementFile file(place.path, standing);
	requireMade(file, place);
	const bool isWritten = file.append(content);
	if(!content.isSound()) fail("cannot read all of " + place.shown() + " in the archive: " + files::lastProblem());
	if(!isWritten) fail("cannot write: " + place.shown() + ": " + files::lastProblem());
	return install(file, place, mode, standing);
}

void atomicFile::link(const std::string& leadingTo, const filePlace& place, standingFile standing) {
	replacementFile link(place.path, standing);
	const bool hasFile = !link.path().empty();
	if(hasFile && link.installLink(leadingTo)) return;
	if(hasFile) refuseAppeared(place, standing);
	fail("cannot make the link " + shownPath::of(place.name) + ": " + files::lastProblem());
}
