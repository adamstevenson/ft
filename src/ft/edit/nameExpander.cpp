#include "nameExpander.h"

#include "files.h"
#include "regex.h"

namespace {
	const std::string PLACEHOLDER = "~\\{(?:file|basename|stem|ext|dir)\\}~";

	std::string partOf(const std::string& path, const std::string& placeholder) {
		if(placeholder == "{basename}") return files::nameOf(path);
		if(placeholder == "{stem}") return files::stemOf(path);
		if(placeholder == "{ext}") return files::extensionOf(path);
		if(placeholder == "{dir}") return files::folderOf(path);
		return path;
	}
}

// In one pass, as the path put in may itself hold {ext}.
std::string nameExpander::apply(const std::string& text, const std::string& path, const flagValues& flags) {
	if(!flags.has("--expand")) return text;
	return regex::replaceEach(PLACEHOLDER, [&](const regex::match& found) { return partOf(path, found[0]); }, text);
}
