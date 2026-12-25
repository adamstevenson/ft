#include "archiveComparison.h"
#include "archiveExtraction.h"
#include "archiveKind.h"
#include "archiveListing.h"
#include "archivePacking.h"
#include "argParser.h"
#include "commands.h"
#include "fail.h"
#include "files.h"
#include "fileTree.h"
#include "fullProgram.h"
#include "wording.h"

#include <climits>

namespace {
	constexpr long long DEFAULT_LIMIT = 100;
	const Strings ACTIONS = {"create", "list", "read", "compare", "extract"};
	const std::string USAGE = "usage: ft archive [--force] [--limit N] [--to <folder>] [--member <name>] "
		"create|list|read|compare|extract"
		" <archive> [path...]";

	long long limitOf(const flagValues& flags, const std::string& action) {
		if(flags.has("--limit")) return positiveNumber::from(flags.text("--limit"), "--limit", LLONG_MAX);
		if(action == "read") return archiveMemberRead::DEFAULT_LINES;
		if(action == "compare") return archiveComparison::DEFAULT_LIMIT;
		return DEFAULT_LIMIT;
	}

	int compared(const std::string& archive, const Strings& others, const std::string& member, long long limit) {
		if(!member.empty()) fail("compare takes whole archives; read takes one member");
		if(others.empty()) fail("compare needs against: the second archive");
		if(others.size() > 1) fail("compare takes two archives: archive and against");
		return archiveComparison::emit(archive, others[0], limit);
	}

	// A member given to list must lead to an archive inside this one.
	int listed(const archiveNesting& nesting, long long limit) {
		const std::string& rest = nesting.rest();
		if(rest.empty()) return archiveListing::report(nesting, limit);
		if(nesting.fileEntry(rest)) {
			fail(rest + " in " + nesting.shown() + " is a file, not an archive; action=\"read\" "
				+ nesting.memberCall(rest) + " reads it");
		}
		std::string near = nesting.nearMisses();
		if(near.empty()) near = "; " + nesting.listCall() + " shows its names";
		fail(nesting.shown() + " holds no archive named " + rest + near);
	}

	int read(const archiveNesting& nesting, const flagValues& flags) {
		const std::string only = nesting.onlyFile();
		const bool holdsOneText = !only.empty() && archiveKind::recognised(only).empty();
		if(!nesting.rest().empty() || holdsOneText) return archiveMemberRead::report(nesting, limitOf(flags, "read"));
		return archiveListing::reportForRead(nesting, limitOf(flags, "list"));
	}

	struct archivePlace {
		std::string archive;
		std::string member;
	};

	// a.zip/in.tar.gz, or "a.zip → in.tar.gz" as a reply shows it, names in.tar.gz inside a.zip, where no such file is
	// there and a.zip is one.
	archivePlace placeOf(const std::string& written, const std::string& member) {
		std::string given = written;
		if(!files::exists(written)) given = text::replace(archiveNesting::INSIDE, "/", written);
		std::string archive = fileTree::shortEnough(given);
		while(!files::exists(archive) && archive != files::folderOf(archive)) archive = files::folderOf(archive);
		if(archive == given || !files::isFile(archive)) return {written, member};
		return {archive, given.substr(archive.size() + 1) + "/" + member};
	}

	class archiveCommand : public ftCommand {
	public:
		std::string name() const override;
		std::string summary() const override;
		std::string helpText() const override;
		Json spec() const override;
		int run(const Strings& arguments) override;
	};
}

commands::Made commands::archive() {
	return std::make_unique<archiveCommand>();
}

std::string archiveCommand::name() const {
	return "archive";
}

std::string archiveCommand::summary() const {
	return "create, list, read a member of, compare or safely extract .zip and .tar archives, compressed or not";
}

std::string archiveCommand::helpText() const {
	return "usage: ft archive [--force] create <archive> <path...>\n"
		"       ft archive [--limit N] [--member <inner archive>] list <archive>\n"
		"       ft archive [--limit N] --member <name> read <archive>\n"
		"       ft archive [--limit N] compare <archive> <against>\n"
		"       ft archive [--force] [--limit N] --to <folder> extract <archive>\n\n"
		"The format follows the name: " + std::string(archiveKind::NAMES) + ". create\n"
		"packs each path under its own name, keeping unix modes and symlinks; into a bare .gz, .xz and the\n"
		"like it compresses the one file it is given (.lz is only read). list says first what the\n"
		"archive holds (files, links, folders, bytes, top-level folders), then each entry with its mode\n"
		"(a zip's with its compressed size and method), marking with ! each entry extract would refuse.\n"
		"read prints one file member's lines without extracting; one given by the end of its name is read\n"
		"when no other ends so, and a member that is an archive is listed. A member inside a nested\n"
		"archive is named through it, as inner.tar.gz/docs/a.txt, for list and read.\n\n"
		"extract writes into to, created if missing, each entry\n"
		"with the mode and time recorded, the mode less the umask unless root extracts. Of entries with\n"
		"one name the last counts.\n\n"
		"compare says how against, a second archive in any of the formats, differs from the first: the\n"
		"files whose bytes changed (never judged by size or date), the files and folders whose mode alone\n"
		"changed, the links whose target changed, and what only one of the two holds. The counts come\n"
		"first, then the names in byte order, files, links and folders apart. When everything in each is\n"
		"under one top folder and the two are named differently (app-1.4/, app-1.5/), the paths leave it\n"
		"out. Exit 2 when the two hold the same.\n\n"
		"RULES:\n"
		"  1. create never replaces an archive without --force, and refuses an archive inside a folder it\n"
		"     packs.\n"
		"  2. extract checks every entry first. An absolute name, a .. segment, a path through a link or a\n"
		"     file, or a link pointing outside to refuses the whole archive, naming each entry; nothing is\n"
		"     written.\n"
		"  3. extract never replaces an existing file without --force, and never writes a file over a\n"
		"     folder or a folder over a file.\n\n"
		+ argParser::optionsHelp(spec());
}

Json archiveCommand::spec() const {
	return Json::object({
		{"tool", "archive"},
		{"input", nullptr},
		{"data", "name, bytes; compare: name, difference"},
		{"examples", Json::list({
			Json::object({{"args", Strings{"list", "{dir}/bundle.zip"}}, {"expect", "result"}}),
			Json::object({{"args", Strings{"compare", "{dir}/bundle.zip", "{dir}/newer.zip"}}, {"expect", "result"}}),
		})},
		{"description", ".zip, .tar, .tar.gz/.xz/.bz2/.zst/.lz4/.br, one file as .xz (tar, unzip, xz): "
			"action=\"create\" with paths; \"list\" (sizes, modes, ! unsafe); \"read\" member (nested: in.tgz/f); "
			"\"compare\" against=\"b.tgz\" (all files, links, modes that differ); "
			"\"extract\" to=\"out\", refusing unsafe entries; force overwrites."},
		{"records", true},
		{"okExits", Json::list({FT_OK, FT_NO_MATCH})},
		{"params", Json::object({
			{"action", Json::object({{"type", "string"}, {"cli", "positional"}, {"required", true},
				{"terse", true}, {"enum", ACTIONS},
				{"description", "create, list, read, compare or extract"}})},
			{"archive", Json::object({{"type", "string"}, {"cli", "positional"}, {"path", true}, {"required", true},
				{"terse", true},
				{"description", "The archive"}})},
			{"against", Json::object({{"type", "string"}, {"cli", "positional"}, {"path", true}, {"terse", true},
				{"description", "compare: the second archive"}})},
			{"paths", Json::object({{"type", "array"}, {"cli", "positional"}, {"path", true},
				{"description", "create: what to pack"}})},
			{"to", Json::object({{"type", "string"}, {"cli", "--to"}, {"path", true}, {"placeholder", "folder"},
				{"description", "extract: target folder"}})},
			{"member", Json::object({{"type", "string"}, {"cli", "--member"}, {"placeholder", "name"},
				{"description", "read: a file; list: an inner archive"}})},
			{"force", Json::object({{"type", "boolean"}, {"cli", "--force"}, {"terse", true},
				{"description", "Replace existing files"}})},
			{"limit", Json::object({{"type", "integer"}, {"cli", "--limit"}, {"placeholder", "N"}, {"terse", true},
				{"description", "Max entries/lines"}})},
		})},
		{"synonyms", Json::object({{"file", "archive"}})},
		{"valueFlags", Json::object({{"action", ACTIONS}})},
	});
}

int archiveCommand::run(const Strings& arguments) {
	const parsedArguments parsed = argParser::parseSpec(spec(), arguments);
	const flagValues& flags = parsed.flags;
	if(parsed.positional.size() < 2 || !text::isOneOf(parsed.positional[0], ACTIONS)) fail(USAGE);
	const std::string& action = parsed.positional[0];
	archivePlace place = {parsed.positional[1], flags.text("--member")};
	if(action == "read" || action == "list") place = placeOf(place.archive, place.member);
	const auto& [archive, member] = place;
	const Strings paths(parsed.positional.begin() + 2, parsed.positional.end());
	const bool isForced = flags.has("--force");
	const long long limit = limitOf(flags, action);
	const bool comparesZip = action == "compare" && !paths.empty()
		&& archiveKind::recognised(paths[0]) == archiveKind::ZIP;
	if(comparesZip || archiveKind::recognised(archive) == archiveKind::ZIP) fullProgram::require();
	if(action == "create") return archivePacking::run(archive, paths, isForced);
	if(action == "compare") return compared(archive, paths, member, limit);
	if(!paths.empty()) fail(action + " takes one archive; paths are for create");
	if(action == "read") return read(archiveNesting(archive, member), flags);
	if(action == "list") return listed(archiveNesting(archive, member), limit);
	if(!member.empty()) {
		fail("extract takes the whole archive; action=\"read\" member=\"" + member + "\" reads one without extracting");
	}
	return archiveExtraction::run(archive, flags.text("--to"), isForced, limit);
}
