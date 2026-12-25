#include "argParser.h"
#include "commands.h"
#include "distinctPlaces.h"
#include "fail.h"
#include "files.h"
#include "fileTree.h"
#include "ftReport.h"
#include "ftSchema.h"
#include "givenFiles.h"
#include "givenPath.h"
#include "linkChain.h"
#include "pathGlob.h"
#include "pathKind.h"
#include "replacementFile.h"
#include "shownPath.h"
#include "treeWalk.h"
#include "wording.h"

#include <algorithm>

namespace {
	constexpr std::size_t LIMIT = 100;
	constexpr const char* UNSEEN_HINT = "ft link on a path inside it checks one";

	// A link to its own place leads nowhere, and one in the place of the file it leads to would lose that file.
	void refuseOwnTarget(const std::string& target, const std::string& link) {
		std::string leadingTo = target;
		if(!text::startsWith(target, "/")) leadingTo = files::folderOf(link) + "/" + target;
		for(const std::string& place : linkChain::of(leadingTo).places()) {
			if(fileTree::located(place) != fileTree::located(link)) continue;
			fail(shownPath::onOneLine(target) + " leads to " + shownPath::of(link)
				+ " itself, so the link would lead nowhere; nothing was changed");
		}
	}

	// Makes the link, and says how: "created" or "replaced".
	std::string make(const std::string& target, const std::string& link, bool mayReplace) {
		const std::optional<struct stat> occupant = files::linkStatus(link);
		const std::string shown = shownPath::of(link);
		if(!occupant) {
			refuseOwnTarget(target, link);
			if(!files::makeLink(target, link)) fail("cannot create " + shown + ": " + files::lastProblem());
			return "created";
		}
		if(pathKind::isFolder(*occupant)) fail(shown + " is a folder; ft link never replaces a folder");
		if(!mayReplace) fail(shown + " already exists (" + pathKind::phrase(*occupant) + "); force=true replaces it");
		refuseOwnTarget(target, link);
		replacementFile replacement(link);
		if(replacement.path().empty() || !replacement.installLink(target)) {
			fail("cannot replace " + shown + ": " + files::lastProblem());
		}
		return "replaced";
	}

	int create(const std::string& target, const std::string& link, bool mayReplace) {
		givenPath::requireCreatable(link);
		const std::string folder = files::folderOf(link);
		if(!files::isFolder(folder)) fail("the folder " + shownPath::of(folder) + " does not exist; nothing was created");
		if(target.empty()) fail("the target is empty; a link needs a path to lead to");
		const std::string made = make(target, link, mayReplace) + " " + shownPath::of(link)
			+ " -> " + shownPath::onOneLine(target);
		const linkChain chain = linkChain::of(link);
		const std::string final = shownPath::of(chain.finalPath());
		if(chain.resolves()) {
			ftReport::verdict(made + " (" + pathKind::of(link) + " at " + final + ")" + ftReport::DONE);
		} else if(chain.isHidden()) {
			ftReport::verdict(made + "; it leads to " + final + ", " + chain.hiddenWords() + ftReport::DONE);
		} else if(chain.loops()) {
			ftReport::verdict(made + ", but it is a loop, which goes round without reaching a file" + ftReport::DONE);
		} else {
			ftReport::verdict(made + ", but it is broken: from " + shownPath::marked(folder)
				+ " it leads to " + final + ", which does not exist"
				+ ftReport::DONE);
		}
		ftReport::row("", link + "\t" + target + "\n");
		return FT_OK;
	}

	std::string chainLine(const std::string& path, const linkChain& chain) {
		if(!chain.isLink()) return shownPath::of(path) + " is not a symlink (" + pathKind::of(path) + ")";
		if(chain.loops()) return "loop: " + chain.text() + " goes round without reaching a file";
		const std::string final = shownPath::of(chain.finalPath());
		if(chain.isBroken()) return "broken: " + chain.text() + " (" + final + " does not exist)";
		if(chain.isHidden()) return chain.text() + " (final: " + final + ", " + chain.hiddenWords() + ")";
		return chain.text() + " (final: " + final + ", " + pathKind::of(path) + ")";
	}

	// One path is answered in the verdict; several get a line each under a count.
	int inspect(const Strings& paths) {
		std::vector<linkChain> chains;
		for(const std::string& path : paths) chains.push_back(linkChain::of(path));
		const std::size_t total = paths.size();
		const long long links = std::count_if(chains.begin(), chains.end(),
			[](const linkChain& chain) { return chain.isLink(); });
		std::string sentence = std::to_string(links) + " of " + std::to_string(total) + " paths are symlinks";
		if(links == 0) sentence = "none of the " + std::to_string(total) + " paths is a symlink";
		if(total == 1) sentence = chainLine(paths[0], chains[0]);
		if(links == 0) return ftReport::noResult(sentence);
		ftReport::verdict(sentence);
		for(std::size_t index = 0; index < total; index++) {
			std::string shown;
			if(total > 1) shown = chainLine(paths[index], chains[index]) + "\n";
			ftReport::row(shown, paths[index] + "\t" + chains[index].finalPath() + "\t" + chains[index].state() + "\n");
		}
		return FT_OK;
	}

	struct brokenLink {
		std::string path;
		std::string target;
		bool loops;
	};

	struct checkedLinks {
		long long count = 0;
		std::vector<brokenLink> broken;
		// Those whose targets nobody can look at.
		Strings hidden;

		void add(const std::string& path) {
			count++;
			if(files::exists(path)) return;
			const linkChain chain = linkChain::of(path);
			if(chain.isHidden()) {
				hidden.push_back(path);
			} else {
				broken.push_back({path, chain.firstTarget(), chain.loops()});
			}
		}
	};

	// Each link once, however many of the folders given lead to it.
	checkedLinks linksIn(const Strings& folders, treeWalk& walk) {
		checkedLinks links;
		const bool canRepeat = distinctPlaces::overlap(folders);
		distinctPlaces places;
		for(const std::string& folder : folders) {
			walk.entries(folder, [&](const walkedEntry& entry) {
				if(entry.isLink() && (!canRepeat || places.add(entry.path()))) links.add(entry.path());
			});
		}
		return links;
	}

	void printBroken(const std::vector<brokenLink>& broken) {
		const std::size_t total = broken.size();
		const std::size_t shownCount = std::min(total, LIMIT);
		for(std::size_t index = 0; index < shownCount; index++) {
			const brokenLink& link = broken[index];
			std::string shown = "  " + shownPath::of(link.path) + " -> " + shownPath::onOneLine(link.target);
			if(link.loops) shown += " (a loop)";
			ftReport::row(shown + "\n", link.path + "\t" + link.target + "\n");
		}
		if(total > LIMIT) ftReport::note(std::to_string(total - LIMIT) + " more broken links");
	}

	int listBroken(const Strings& folders) {
		treeWalk walk({".git"});
		const auto [count, broken, hidden] = linksIn(folders, walk);
		Strings shownFolders;
		for(const std::string& folder : folders) shownFolders.push_back(shownPath::marked(folder));
		const std::string where = text::join(", ", shownFolders);
		const std::string checked = quantity::readable(count, "link", "links");
		std::string uncertain;
		if(!hidden.empty()) uncertain = "cannot look at the targets of " + briefList::ofPaths(hidden);
		if(broken.empty()) {
			if(!uncertain.empty()) uncertain = "; " + uncertain;
			return ftReport::noResult("no broken links under " + where + " (" + checked + " checked)" + uncertain
				+ walk.unseenWords(UNSEEN_HINT));
		}
		ftReport::verdict(quantity::readable(std::ssize(broken), "broken link", "broken links")
			+ " under " + where + " (of " + checked + ")");
		printBroken(broken);
		ftReport::note(uncertain);
		walk.notes(UNSEEN_HINT);
		return FT_OK;
	}

	class linkCommand : public ftCommand {
	public:
		std::string name() const override;
		std::string summary() const override;
		std::string helpText() const override;
		Json spec() const override;
		int run(const Strings& arguments) override;
	};
}

commands::Made commands::link() {
	return std::make_unique<linkCommand>();
}

std::string linkCommand::name() const {
	return "link";
}

std::string linkCommand::summary() const {
	return "create a symlink, show where links lead, or list the broken ones under a folder";
}

std::string linkCommand::helpText() const {
	return "usage: ft link [--force] --target <target> <link>   create a symlink\n"
		"       ft link <path...>                             show where each leads\n"
		"       ft link --broken <folder...>                  list the broken links under them\n\n"
		"The target is stored as written; a relative one counts from the link's folder, and a link to a\n"
		"missing target is made but called broken. An existing file or link is replaced only with\n"
		"--force, a folder never.\n\n"
		+ argParser::optionsHelp(spec());
}

Json linkCommand::spec() const {
	return Json::object({
		{"tool", "link"},
		{"input", "paths"},
		{"data", "link, target; inspecting: path, final path, state; broken: path, target"},
		{"examples", Json::list({
			Json::object({{"args", Json::list({"--target", "notes.txt", "{dir}/alias.txt"})}, {"expect", "result"}}),
			Json::object({{"args", Json::list({"{dir}/notes.txt"})}, {"expect", "noResult"}}),
		})},
		{"description", "Symlinks (ln -s, readlink -f, find -xtype l): target=\"t\" link=\"l\" creates one; "
			"paths=[...] shows each chain to its final target; broken=\"dir\" lists broken links. "
			"Never replaces a path unless force=true."},
		{"params", Json::object({
			{"target", Json::object({{"type", "string"}, {"cli", "--target"}, {"placeholder", "target"},
				{"description", "What the new link points to"}})},
			{"link", Json::object({{"type", "string"}, {"cli", "positional"}, {"path", true}, {"terse", true},
				{"description", "The link to create"}})},
			{"paths", sharedParams::param("paths", Json::object({{"cli", "positional"}, {"path", true}}))},
			{"broken", Json::object({{"type", "string"}, {"cli", "positional"}, {"flag", "--broken"}, {"placeholder", "folder"},
				{"path", true},
				{"description", "List broken links under this folder"}})},
			{"force", Json::object({{"type", "boolean"}, {"cli", "--force"}, {"description", "Replace a file or link"}})},
		})},
		{"okExits", Json::list({FT_OK, FT_NO_MATCH})},
		{"records", true},
	});
}

int linkCommand::run(const Strings& arguments) {
	const parsedArguments parsed = argParser::parseSpec(spec(), arguments);
	const Strings& given = parsed.positional;
	const bool isCreating = parsed.flags.has("--target") && !parsed.flags.has("--broken");
	if(isCreating && given.size() != 1) {
		fail("usage: ft link [--force] --target <target> <link>: target takes one link, the path to create");
	}
	if(isCreating) return create(parsed.flags.text("--target"), givenPath::tidy(given[0]), parsed.flags.has("--force"));
	if(given.empty() && parsed.flags.has("--broken")) fail("usage: ft link --broken <folder...>");
	if(given.empty()) fail("usage: ft link --target <target> <link>, ft link <path...> or ft link --broken <folder>");
	caseMisses globCaseMisses;
	const Strings paths = givenFiles::existing(given, globCaseMisses);
	if(parsed.flags.has("--broken")) return listBroken(paths);
	const int exit = inspect(paths);
	if(exit == FT_OK) globCaseMisses.writeNote(pathGlob::caseSelector(globCaseMisses));
	return exit;
}
