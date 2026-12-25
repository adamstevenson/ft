#include "transcript.h"

#include "fail.h"
#include "files.h"
#include "jsonLine.h"
#include "process.h"
#include "stateFolder.h"
#include "wallClock.h"

transcript::transcript() {
	const std::string folder = stateFolder::of("codeloop");
	if(!files::isFolder(folder) && !files::makeFolder(folder, 0700, true)) {
		fail("codeloop: cannot make " + folder + " for the transcript: " + files::lastProblem());
	}
	const std::string started = wallClock::format("Ymd-His", wallClock::now(), wallClock::machineZone());
	const std::string reserved = files::newTemporary(folder, started + "-");
	ownPath = reserved + ".jsonl";
	if(reserved.empty() || !files::rename(reserved, ownPath)) {
		fail("codeloop: cannot make a transcript in " + folder + ": " + files::lastProblem());
	}
}

// A full disk is said once and does not stop the run, whose result is in the project.
void transcript::addEvent(std::string_view line) {
	if(isBroken || files::append(ownPath, std::string(line) + "\n")) return;
	isBroken = true;
	console::err("codeloop: the transcript ends here, as it cannot be written: " + files::lastProblem() + "\n");
}

void transcript::addOwn(const std::string& event, const Json& fields) {
	const Json entry = Json::object({{"type", "codeloop"}, {"event", event}}).with(fields);
	addEvent(jsonLine(entry));
}
