#include "argParser.h"
#include "commands.h"
#include "fail.h"
#include "files.h"
#include "ftReport.h"
#include "regex.h"
#include "scratchSpace.h"
#include "wording.h"

namespace {
	const Strings ACTIONS = {"new", "list", "clean"};
	const std::string USAGE = "usage: ft tmp [--folder] [--name <ending>] [new|list|clean]";
	const std::string ENDING = "~^[A-Za-z0-9._-]+$~";

	std::string endingFrom(const std::string& name) {
		if(name.empty()) return "";
		if(!regex::matches(ENDING, name) || text::trim(name, ".").empty()) {
			fail("name may hold letters, digits, dots, dashes and underscores only, not '" + name + "'");
		}
		return name;
	}

	int make(const scratchSpace& space, const flagValues& flags) {
		const std::string ending = endingFrom(flags.text("--name"));
		if(flags.has("--folder")) {
			const std::string path = space.makeFolder(ending);
			ftReport::verdict("created empty scratch folder, no need to check: " + path);
			ftReport::row("", path + "\n");
			return FT_OK;
		}
		const std::string path = space.makeFile(ending);
		ftReport::verdict("created empty scratch file, no need to check: " + path);
		ftReport::row("", path + "\n");
		ftReport::file(path);
		return FT_OK;
	}

	int listMade(const scratchSpace& space) {
		const orderedMap<std::string, bool> made = space.madePaths();
		if(made.empty()) return ftReport::noResult("ft tmp has made nothing in " + space.root());
		ftReport::verdict(quantity::of(made.size(), "scratch path", "scratch paths")
			+ " ft tmp made in " + space.root());
		for(const auto& [path, isMine] : made) {
			std::string kind = "folder";
			std::string bytes = "0";
			if(!files::isFolder(path)) {
				kind = "file";
				bytes = std::to_string(files::size(path));
				ftReport::file(path);
			}
			const std::string age = duration::ago(files::modified(path));
			std::string maker;
			if(!isMine) maker = " (another session's)";
			ftReport::row(text::padRight(kind, 6) + " " + text::padLeft(bytes, 8) + "  "
				+ text::padLeft(age, 9) + "  " + path + maker + "\n",
				path + "\t" + bytes + "\n");
		}
		return FT_OK;
	}

	// "; kept 2 that other sessions made: /tmp/ft-me/ab12, /tmp/ft-me/cd34", '' when there are none.
	std::string keptWords(const Strings& others) {
		if(others.empty()) return "";
		return "; kept " + std::to_string(others.size()) + " that other sessions made: " + briefList::ofPaths(others);
	}

	int clean(const scratchSpace& space) {
		const scratchSpace::cleaning outcome = space.clean();
		const std::string kept = keptWords(outcome.others);
		if(outcome.removed.empty() && outcome.failed.empty()) {
			return ftReport::noResult("nothing to clean: no scratch path this session "
				"made with ft tmp is left in " + space.root() + kept);
		}
		Strings parts;
		if(!outcome.removed.empty()) {
			parts.push_back("removed "
				+ quantity::of(outcome.removed.size(), "scratch path", "scratch paths")
				+ " ft tmp made in " + space.root());
		}
		if(!outcome.failed.empty()) parts.push_back("could not remove " + briefList::of(outcome.failed));
		if(outcome.gone > 0) parts.push_back(std::to_string(outcome.gone) + " had already gone");
		std::string text = text::join("; ", parts);
		text += kept;
		const std::size_t listed = outcome.failed.size() + outcome.others.size();
		const long long others = space.entryCount() - static_cast<long long>(listed);
		if(others > 0) text += "; left " + quantity::of(others, "other entry", "other entries") + " there alone";
		ftReport::verdict(text);
		for(const std::string& path : outcome.removed) ftReport::row(path + "\n", path + "\n");
		if(!outcome.failed.empty()) return FT_ERROR;
		return FT_OK;
	}

	class tmpCommand : public ftCommand {
	public:
		std::string name() const override;
		std::string summary() const override;
		std::string helpText() const override;
		Json spec() const override;
		int run(const Strings& arguments) override;
	};
}

commands::Made commands::tmp() {
	return std::make_unique<tmpCommand>();
}

std::string tmpCommand::name() const {
	return "tmp";
}

std::string tmpCommand::summary() const {
	return "make scratch files and folders no other job clobbers, and clean up only those";
}

std::string tmpCommand::helpText() const {
	return USAGE + "\n\n"
		"new (the default) makes an empty scratch file, or a folder with --folder, and prints its\n"
		"absolute path. It lives under $CLAUDE_JOB_DIR/tmp when that is set, so parallel jobs never\n"
		"meet, else under the system temp dir in ft-<user>. list shows what ft tmp made there; clean\n"
		"removes those this session made, listing them, and leaves every other entry alone.\n\n"
		+ argParser::optionsHelp(spec());
}

Json tmpCommand::spec() const {
	return Json::object({
		{"tool", "tmp"},
		{"input", nullptr},
		{"data", "path; list: path, bytes"},
		{"examples", Json::list({Json::object({{"args", Strings{"new"}}, {"expect", "result"}})})},
		{"description", "A scratch file or folder no other job will clobber (mktemp, mktemp -d); prints its path. "
			"action=\"list\" shows what ft tmp made; \"clean\" removes this session's."},
		{"records", true},
		{"okExits", Json::list({FT_OK, FT_NO_MATCH})},
		{"params", Json::object({
			{"action", Json::object({{"type", "string"}, {"cli", "positional"}, {"terse", true}, {"enum", ACTIONS},
				{"description", "new (default), list or clean"}})},
			{"folder", Json::object({{"type", "boolean"}, {"cli", "--folder"},
				{"description", "Make a folder, not a file"}})},
			{"name", Json::object({{"type", "string"}, {"cli", "--name"}, {"placeholder", "ending"},
				{"description", "How the name ends, e.g. out.json"}})},
		})},
	});
}

int tmpCommand::run(const Strings& arguments) {
	const parsedArguments parsed = argParser::parseSpec(spec(), arguments);
	if(parsed.positional.size() > 1) fail(USAGE);
	std::string action = "new";
	if(!parsed.positional.empty()) action = parsed.positional[0];
	const scratchSpace space = scratchSpace::forThisJob();
	if(action == "new") return make(space, parsed.flags);
	if(action == "list") return listMade(space);
	if(action == "clean") return clean(space);
	fail(USAGE);
}
