#include "digestCheck.h"

#include "fail.h"
#include "fileDigests.h"
#include "ftReport.h"
#include "hash.h"
#include "regex.h"
#include "shownPath.h"
#include "unreadFiles.h"
#include "wording.h"

namespace {
	const std::string HEX = "~^[0-9a-fA-F]+$~";

	std::string oneVerdict(const std::string& name, const std::string& algorithm, bool isSame) {
		if(isSame) return "OK: the " + algorithm + " of " + name + " is the digest given";
		return "FAILED: the " + algorithm + " of " + name + " is NOT the digest given";
	}

	std::string verdictOf(const Strings& files, const Strings& matching, const std::string& algorithm) {
		if(files.size() == 1) return oneVerdict(shownPath::of(files[0]), algorithm, !matching.empty());
		const std::string all = std::to_string(files.size()) + " files";
		if(matching.empty()) return "none of " + all + " has the " + algorithm + " given";
		return "the " + algorithm + " given is that of " + std::to_string(matching.size()) + " of " + all + ": "
			+ briefList::ofPaths(matching);
	}
}

std::string digestCheck::algorithmOf(const std::string& digest) {
	if(!regex::matches(HEX, digest)) return "";
	const std::size_t length = digest.size();
	if(length == 32) return "md5";
	if(length == 40) return "sha1";
	if(length == 64) return "sha256";
	if(length == 128) return "sha512";
	return "";
}

int digestCheck::ofText(const std::string& digest, const std::string& text) {
	const std::string algorithm = algorithmOf(digest);
	const std::string sum = hash::ofText(text, algorithm);
	const bool isSame = sum == text::lower(digest);
	ftReport::verdict(oneVerdict("the text given", algorithm, isSame));
	ftReport::row(sum + "  -\n", sum + "\t-\n");
	if(!isSame) return FT_NO_MATCH;
	return FT_OK;
}

int digestCheck::ofFiles(const std::string& digest, const std::vector<hashInput>& files) {
	const std::string algorithm = algorithmOf(digest);
	const std::string wanted = text::lower(digest);
	std::vector<digestJob> jobs;
	for(const hashInput& file : files) jobs.push_back({file.path, algorithm, file.size});
	const std::vector<fileDigest> digests = fileDigests::of(jobs);
	const std::size_t count = digests.size();
	Strings read;
	Strings matching;
	unreadFiles unread;
	for(std::size_t index = 0; index < count; index++) {
		const auto& [hex, problem] = digests[index];
		if(hex.empty()) {
			unread.add(files[index].path, problem);
			continue;
		}
		read.push_back(files[index].path);
		if(hex == wanted) matching.push_back(files[index].path);
	}
	if(read.empty()) fail(unread.refusal());
	ftReport::verdict(verdictOf(read, matching, algorithm) + unread.clause());
	for(std::size_t index = 0; index < count; index++) {
		const std::string& hex = digests[index].hex;
		const std::string& path = files[index].path;
		if(hex.empty()) continue;
		ftReport::row(hex + "  " + shownPath::of(path) + "\n", hex + "\t" + path + "\n");
		ftReport::file(path);
	}
	unread.writeNote();
	if(matching.empty()) return FT_NO_MATCH;
	return FT_OK;
}
