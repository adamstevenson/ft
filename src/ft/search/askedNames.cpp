#include "askedNames.h"

#include "fileFormats.h"
#include "files.h"
#include "nameGlobs.h"

askedNames::askedNames(const Strings& globs) : globs(globs) {
	for(const std::string& glob : globs) {
		if(glob != "*." + files::extensionOf(glob)) continue;
		const Strings ofFormat = fileFormats::of(glob, "").extensions();
		extensions.insert(ofFormat.begin(), ofFormat.end());
	}
}

bool askedNames::holds(const std::string& name) const {
	if(globs.empty() || nameGlobs::anyMatch(name, globs)) return true;
	return extensions.contains(text::lower(files::extensionOf(name)));
}
