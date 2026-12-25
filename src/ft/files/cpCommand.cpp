#include "argParser.h"
#include "commands.h"
#include "fail.h"
#include "ftReport.h"
#include "transferJob.h"
#include "wording.h"

namespace {
	const transferVerb VERB = {"copy", "copied", true};

	class cpCommand : public ftCommand {
	public:
		std::string name() const override;
		std::string summary() const override;
		std::string helpText() const override;
		Json spec() const override;
		int run(const Strings& arguments) override;
	};
}

commands::Made commands::cp() {
	return std::make_unique<cpCommand>();
}

std::string cpCommand::name() const {
	return "cp";
}

std::string cpCommand::summary() const {
	return "copy files and folders, never overwriting unless forced";
}

std::string cpCommand::helpText() const {
	return "usage: ft cp [--force] <from...> <to>\n\n"
		"Copies each path; a folder copies whole. With one source, to is the copy's path,\n"
		"or an existing folder to copy into; several sources need to to be an existing\n"
		"folder. File modes are kept, and a symlink is copied as a symlink.\n\n"
		"RULES:\n"
		"  1. An existing file is never replaced without --force; the refusal names each\n"
		"     one, and nothing is copied. With --force the new file has the mode and access\n"
		"     control list of the one it replaces, and its owner and group where you may give\n"
		"     them (a note says where not). A folder merges into one already there.\n"
		"  2. A folder never copies into itself.\n\n"
		+ argParser::optionsHelp(spec());
}

Json cpCommand::spec() const {
	return Json::object({
		{"tool", "cp"},
		{"input", nullptr},
		{"data", "destination path"},
		{"examples", Json::list({Json::object({{"args", Json::list({"{dir}/notes.txt", "{dir}/copied.txt"})},
			{"expect", "result"}})})},
		{"description", "Copy, keeping modes and symlinks (cp -a): from=\"a\" to=\"b\"; from=[\"a\",\"b\"] to=\"dir\"; "
			"moves=[{from,to},...]. "
			"Never overwrites unless force=true: folders merge, replaced files keep modes."},
		{"params", transferJob::params("Copy's path, or a folder to copy into")},
		{"requiredOneOf", Json::list({"from", "moves"})},
		{"records", true},
	});
}

int cpCommand::run(const Strings& arguments) {
	const parsedArguments parsed = argParser::parseSpec(spec(), arguments);
	transferJob job = transferJob::fromCommandLine(parsed, VERB, "cp");
	if(!parsed.flags.has("--force")) {
		job.refuseSharedPlaces();
		job.refuseOverwrites();
	}
	const Strings handedOver = job.copyAll();
	job.printReport();
	if(!handedOver.empty()) {
		ftReport::note("another owner or group than before, as only root can give a file away: " + briefList::ofPaths(handedOver));
	}
	return FT_OK;
}
