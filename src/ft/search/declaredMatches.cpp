#include "declaredMatches.h"

#include "declarationScan.h"
#include "fileFormats.h"
#include "files.h"
#include "regex.h"
#include "shownPath.h"
#include "toolMentions.h"

#include <algorithm>

namespace {
	constexpr long long LEAST_MATCHES = 3;
	constexpr long long LARGEST_FILE = 1048576;
}

std::string declaredMatches::note(const std::string& path, const std::string& pattern, long long matchCount) {
	if(matchCount < LEAST_MATCHES || !files::isFile(path) || files::size(path) > LARGEST_FILE) return "";
	const fileFormat& format = fileFormats::of(path);
	if(!format.isProgram()) return "";
	const std::unique_ptr<byteStream> stream = byteStream::ofFile(path);
	if(!stream) return "";
	const declarationScan scan = declarationScan::of(*stream, format);
	const auto declared = std::count_if(scan.declarations().begin(), scan.declarations().end(),
		[&](const auto& declaration) { return regex::matches(pattern, declaration.second); });
	if(declared != matchCount) return "";
	return toolMentions::advice("each match is where a declaration starts; ft_outline file=" + shownPath::of(path)
		+ " gives the lines each one covers, for its length or its end");
}
