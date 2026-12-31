#include "batchTool.h"
#include "callAdvisor.h"
#include "files.h"
#include "ftCall.h"
#include "givenValue.h"
#include "pathGlob.h"
#include "skippedFolders.h"
#include "treeWalk.h"
#include "wallClock.h"

namespace {
	// The files an ft_encoding call is to convert, named alone, by a glob or by their folder. A mere check has none.
	Json::List filesConverted(const Json& arguments) {
		Json::List converted;
		if(!arguments["to_utf8"].truthy() && !arguments["to_lf"].truthy()) return converted;
		treeWalk walk(skippedFolders::BULKY);
		const Json named = ftCall::separated(arguments["files"], arguments["base"]);
		for(const std::string& path : calledWith::resolved(givenValue::list(named), arguments)) {
			Strings found = {path};
			if(pathGlob::isPattern(path) && !files::exists(path)) found = pathGlob::expand(path);
			for(const std::string& place : found) {
				if(!files::isFolder(place)) {
					converted.push_back(place);
					continue;
				}
				walk.entries(place, [&converted](const walkedEntry& entry) {
					if(entry.isFile()) converted.push_back(entry.path());
				});
			}
		}
		return converted;
	}

	Json::List filesNamed(const std::string& tool, const Json& arguments) {
		if(tool == "ft_write") return {arguments["file"]};
		if(tool == "ft_replace") return givenValue::list(arguments["files"]);
		if(tool == "ft_encoding") return filesConverted(arguments);
		if(tool == "ft_http") return {arguments["save"]};
		if(tool == "ft_decode") return {arguments["to"]};
		Json::List named;
		if(tool != "ft_batch") return named;
		for(const Json& edit : batchTool::editsIn(arguments)) named.push_back(edit["file"]);
		return named;
	}

	// One key for a file, however a call spells its path.
	std::string keyOf(const std::string& file) {
		return files::resolved(file).value_or(file);
	}
}

Strings writtenFiles::notesFor(const std::string&, const Json&) {
	return {};
}

void writtenFiles::remember(const std::string& tool, const Json& arguments) {
	for(const calledWith::call& call : calledWith::calls(tool, arguments)) {
		if(!call.arguments["dry"].truthy()) stamp(filesNamed(call.tool, call.arguments), call.arguments);
	}
}

void writtenFiles::rememberRefusal(const std::string& tool, const Json& arguments, const std::string& answer) {
	if(tool != "ft_batch") return;
	Json::List written;
	const Json report = Json::parse(answer).value;
	for(const Json& file : report["written"].items()) written.push_back(file["file"]);
	stamp(written, arguments);
}

void writtenFiles::stamp(const Json::List& files, const Json& arguments) {
	for(const std::string& file : calledWith::resolved(files, arguments)) {
		// A file may have the letters of a glob in its name: app/[id]/page.tsx.
		if(!calledWith::isGlob(file) || files::exists(file)) writtenAt[keyOf(file)] = wallClock::preciseNow();
	}
}

bool writtenFiles::wroteLast(const std::string& file) const {
	const auto written = writtenAt.find(keyOf(file));
	return written != writtenAt.end() && files::exists(file) && static_cast<double>(files::modified(file))
		<= written->second;
}
