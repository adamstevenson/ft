#include "batchTool.h"
#include "callAdvisor.h"
#include "files.h"
#include "givenValue.h"
#include "wallClock.h"

namespace {
	Json::List filesNamed(const std::string& tool, const Json& arguments) {
		if(tool == "ft_write") return {arguments["file"]};
		if(tool == "ft_replace") return givenValue::list(arguments["files"]);
		Json::List named;
		if(tool != "ft_batch") return named;
		for(const Json& edit : batchTool::editsIn(arguments)) named.push_back(edit["file"]);
		return named;
	}
}

Strings writtenFiles::notesFor(const std::string&, const Json&) {
	return {};
}

void writtenFiles::remember(const std::string& tool, const Json& arguments) {
	if(!arguments["dry"].truthy()) stamp(filesNamed(tool, arguments), arguments);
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
		if(!calledWith::isGlob(file)) writtenAt[file] = wallClock::preciseNow();
	}
}

bool writtenFiles::wroteLast(const std::string& file) const {
	const auto written = writtenAt.find(file);
	return written != writtenAt.end() && files::exists(file) && static_cast<double>(files::modified(file))
		<= written->second;
}
