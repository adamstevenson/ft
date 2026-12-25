#include "programTools.h"

#include "cappedRun.h"
#include "exitStatus.h"
#include "fail.h"
#include "files.h"
#include "ftSettings.h"
#include "givenPath.h"
#include "givenValue.h"
#include "settingsFile.h"

namespace {
	std::string folderIn(const Json& arguments) {
		std::string folder = settingsFile::expanded("~/");
		if(!arguments["dir"].isNull()) folder = givenValue::text(arguments, "dir");
		if(!text::startsWith(folder, "/")) fail("ft_rs: dir must be an ABSOLUTE path, the folder the relay runs in");
		folder = givenPath::tidy(folder);
		if(!files::isFolder(folder)) fail("ft_rs: no such directory: " + folder);
		return folder;
	}
}

ftResult remoteShell::run(const Json& arguments) {
	const std::string command = givenValue::text(arguments, "command");
	if(command.empty()) fail("ft_rs: command is required");
	if(text::contains(command, "\n")) fail("ft_rs: command must be a single line, as the relay takes one per call");
	const std::string folder = folderIn(arguments);
	const std::string relay = ftSettings::current().relayPath();
	if(relay.empty()) fail("ft_rs: the relay program is not there any more, or cannot be run");
	const long long timeout = cappedRun::timeoutIn(arguments);
	const cappedRun::capture capture = cappedRun::of({.tool = "ft_rs", .command = {relay, command},
		.folder = folder, .timeout = timeout});
	std::string status = "exit " + std::to_string(capture.exit);
	if(capture.timedOut) status = cappedRun::killedAfter(timeout) + "; a longer timeout may let it finish";
	const bool isRelayLimit = !capture.timedOut && capture.exit == exitStatus::TIMED_OUT;
	if(isRelayLimit) status += ", the code of a time limit of the relay's own";
	return cappedRun::result(status + cappedRun::timing(capture, timeout), capture);
}
