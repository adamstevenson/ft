#include "diffSide.h"

#include "fail.h"
#include "shownPath.h"
#include "wording.h"

namespace {
	constexpr long long MAX_BYTES = 67108864;
}

diffSide diffSide::ofFile(const std::string& path) {
	if(!files::isFile(path)) fail("no file " + path);
	const long long size = files::size(path);
	if(size > MAX_BYTES) fail(shownPath::of(path) + " is " + byteSize::label(size) + "; ft diff reads files up to 64MB");
	std::optional<std::string> content = files::read(path);
	if(!content) fail("cannot read " + shownPath::of(path) + ": " + files::lastProblem());
	diffSide side;
	side.ownLabel = shownPath::of(path);
	side.bytes = std::move(*content);
	side.ownPath = path;
	return side;
}

diffSide diffSide::ofText(const std::string& label, const std::string& content) {
	diffSide side;
	side.ownLabel = label;
	side.bytes = content;
	side.temporary = std::make_unique<temporaryFile>("ft-diff-");
	side.ownPath = side.temporary->path();
	if(side.ownPath.empty() || !files::write(side.ownPath, content)) {
		fail("cannot write a temporary file for diff: " + files::lastProblem() + " in " + files::temporaryFolder());
	}
	return side;
}
