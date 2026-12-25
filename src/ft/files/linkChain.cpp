#include "linkChain.h"

#include "files.h"
#include "fileTree.h"
#include "regex.h"
#include "shownPath.h"
#include "text.h"

#include <algorithm>
#include <cerrno>
#include <cstring>

namespace {
	const std::string DESCRIPTOR_LINK = "~^/proc/(\\d+)/fd/(\\d+)$~";
	const std::string ROLE_LINK = "~^/proc/(\\d+)/(cwd|exe|root)$~";

	// Where the target lies, each folder on the way as the system resolves it: a .. after a linked folder counts
	// from the folder that link leads to.
	std::string targetPath(const std::string& link, const std::string& target) {
		std::string path = target;
		if(!text::startsWith(target, "/")) path = files::folderOf(link) + "/" + target;
		const std::string name = files::nameOf(path);
		if(name == "." || name == "..") return files::resolved(path).value_or(fileTree::located(path));
		return fileTree::located(path);
	}
}

linkChain linkChain::of(const std::string& path) {
	linkChain chain;
	std::string current = path;
	while(files::isLink(current)) {
		const bool isSeen = std::any_of(chain.hops.begin(), chain.hops.end(),
			[&](const hop& earlier) { return earlier.link == current; });
		if(isSeen || chain.hops.size() >= MOST_LINKS) break;
		const std::string target = files::linkTarget(current).value_or("");
		chain.hops.push_back({current, target});
		current = targetPath(current, target);
	}
	chain.final = current;
	chain.findEnd(path);
	chain.magic = chain.isLink() && chain.resolves() && !files::exists(current);
	return chain;
}

// Asked of the system and not of the final path, as only the system knows which folders it passed.
void linkChain::findEnd(const std::string& path) {
	struct stat found;
	if(::stat(path.c_str(), &found) == 0) return;
	const int reason = errno;
	if(reason == ELOOP) {
		end = ending::loop;
	} else if(reason == ENOENT || reason == ENOTDIR) {
		end = ending::missing;
	} else {
		end = ending::hidden;
		obstacle = std::strerror(reason);
	}
}

std::string linkChain::followed(const std::string& path) {
	if(!files::isLink(path)) return path;
	return files::resolved(path).value_or("");
}

Strings linkChain::places() const {
	Strings paths;
	for(const hop& step : hops) paths.push_back(step.link);
	paths.push_back(final);
	return paths;
}

std::string linkChain::magicWords() const {
	const std::string& link = hops[0].link;
	if(const auto found = regex::first(DESCRIPTOR_LINK, link)) return "fd " + (*found)[2] + " of pid " + (*found)[1];
	const std::optional<regex::match> found = regex::first(ROLE_LINK, link);
	if(!found) return "a /proc link";
	std::string role = "the root folder";
	if((*found)[2] == "cwd") role = "the working folder";
	if((*found)[2] == "exe") role = "the program";
	return role + " of pid " + (*found)[1];
}

std::string linkChain::shownTarget() const {
	return shownPath::onOneLine(firstTarget());
}

std::string linkChain::text() const {
	std::string shown = shownPath::of(hops[0].link);
	for(const hop& step : hops) shown += " -> " + shownPath::onOneLine(step.target);
	return shown;
}

std::string linkChain::state() const {
	if(loops()) return "loop";
	if(isBroken()) return "broken";
	if(isHidden()) return "no access";
	return "ok";
}

std::string linkChain::deadEndText() const {
	if(loops()) return "is a symlink loop: " + text();
	if(isHidden()) return "is a symlink to " + shownTarget() + ", " + hiddenWords();
	return "is a broken symlink to " + shownTarget();
}

std::string linkChain::arrow() const {
	const std::string pointing = " -> " + shownTarget();
	if(resolves()) return pointing;
	return pointing + " (" + state() + ")";
}

std::string linkChain::targetWords() const {
	const std::size_t count = hops.size();
	const auto relative = static_cast<std::size_t>(std::count_if(hops.begin(), hops.end(),
		[](const hop& step) { return !::text::startsWith(step.target, "/"); }));
	if(relative == 0 && count == 1) return "absolute target";
	if(relative == 0) return "absolute targets";
	if(count == 1) return "relative target, read from the link's folder";
	if(relative == count) return "relative targets, read from each link's folder";
	return std::to_string(relative) + " of " + std::to_string(count) + " targets relative, read from each link's folder";
}
