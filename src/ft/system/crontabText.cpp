#include "crontabText.h"

#include "files.h"
#include "ftReport.h"
#include "regex.h"
#include "shownPath.h"
#include "toolMentions.h"

namespace {
	const std::string SETTING = "~^(?:CRON_TZ|SHELL)=~m";
	// Five fields, the minute and hour numbers, steps or *, then a command; or an @nickname and a command.
	const std::string ENTRY = "~^[ \\t]*(?:@(?:reboot|yearly|annually|monthly|weekly|daily|midnight|hourly)"
		"|[\\d*][\\d*,/-]*[ \\t]+[\\d*][\\d*,/-]*(?:[ \\t]+[\\w*][\\w*,/-]*){3})[ \\t]+\\S~m";
	// Only the top of a file is read to tell.
	constexpr std::size_t HEAD_BYTES = 65536;
}

bool crontabText::isSystemPlace(const std::string& path) {
	return files::nameOf(path) == "crontab" || files::nameOf(files::folderOf(path)) == "cron.d";
}

bool crontabText::holds(const std::string& path) {
	if(isSystemPlace(path)) return true;
	const std::string head = files::readPart(path, 0, HEAD_BYTES).value_or("");
	return regex::matches(SETTING, head) && regex::matches(ENTRY, head);
}

void crontabText::writeNote(const std::string& path) {
	if(!files::isFile(path) || !holds(path)) return;
	ftReport::note(toolMentions::advice("ft_cron file=" + shownPath::of(path) + " from=\"<time>\" gives each entry's next"
		" run (cron ORs day-of-month with day-of-week)"));
}
