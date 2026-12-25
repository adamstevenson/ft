#include "skipLog.h"

#include "claudeFolder.h"
#include "files.h"
#include "process.h"
#include "wallClock.h"

skipLog::skipLog(const std::string& name) : path(claudeFolder::ofUser().path + "/" + name) {}

void skipLog::add(const std::string& reason, const std::string& detail) const {
	const std::string line = wallClock::format("Y-m-d H:i:s", wallClock::now()) + "  " + reason + "  " + detail + "\n";
	if(files::append(path, line)) return;
	console::err("cannot write " + path + ": " + files::lastProblem() + "\n" + line);
}
