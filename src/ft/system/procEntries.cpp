#include "procEntries.h"

#include "fail.h"
#include "files.h"
#include "ftReport.h"
#include "regex.h"
#include "secretMask.h"
#include "toolMentions.h"

namespace {
	const std::string ENTRIES_FILE = "~^/proc/(?:\\d+|self|thread-self)/(?:task/\\d+/)?(environ|cmdline)$~";
	constexpr std::string_view SEPARATOR("\0", 1);

	std::string withValueMasked(const std::string& entry) {
		const std::size_t equals = entry.find('=');
		if(equals == text::npos) return entry;
		const std::string name = entry.substr(0, equals);
		return name + "=" + secretMask::shown(name, entry.substr(equals + 1));
	}
}

bool procEntries::applies(const std::string& path) {
	return regex::matches(ENTRIES_FILE, path);
}

std::string procEntries::text(const std::string& path) {
	const std::optional<std::string> raw = files::read(path);
	if(!raw) fail("cannot read " + path + ": " + files::lastProblem());
	if(raw->empty()) return "";
	Strings entries = text::split(SEPARATOR, text::trimRight(*raw, SEPARATOR));
	if(files::nameOf(path) == "environ") {
		for(std::string& entry : entries) entry = withValueMasked(entry);
		ftReport::note("NUL-separated: one variable per line, secret values masked"
			+ toolMentions::advice(" as ft_env masks them"));
	} else {
		ftReport::note("NUL-separated: one argument per line");
	}
	return text::join("\n", entries) + "\n";
}
