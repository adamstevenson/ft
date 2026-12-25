#include "folderProcesses.h"

#include "callSession.h"
#include "files.h"
#include "procTable.h"
#include "regex.h"
#include "shownPath.h"
#include "toolMentions.h"
#include "wording.h"

#include <algorithm>

namespace {
	constexpr std::size_t SHOWN = 6;

	// What stands before a path that starts there: no part of a longer path, or the letter of an option written with its
	// value, or the slashes of a URL.
	const std::string PATH_START = "(?:(?<![\\w./~+\\x80-\\xff-])|(?<=\\s-\\w)|(?<=://))";
	const std::string PATH_END = "(?=[/\\s:;,'\"&|<>()]|$)";

	struct tiedProcess {
		long long pid = 0;
		std::string command;
		// Nothing when this user may not read it.
		std::optional<std::string> folder;
	};

	Strings realFolders(const Strings& folders) {
		Strings roots;
		for(const std::string& folder : folders) {
			const std::string real = files::resolved(folder).value_or("/");
			if(real != "/" && files::isFolder(real) && !text::isOneOf(real, roots)) roots.push_back(real);
		}
		return roots;
	}

	std::vector<tiedProcess> tiedTo(const Strings& roots) {
		std::vector<tiedProcess> tied;
		for(const long long pid : procTable::pids()) {
			const std::string command = procTable::commandLine(pid);
			if(command.empty()) continue;
			const std::optional<std::string> folder = procTable::folderOf(pid);
			const bool worksInside = folder && std::any_of(roots.begin(), roots.end(),
				[&](const std::string& root) { return files::isAtOrInside(*folder, root); });
			const auto isNamed = [&](const std::string& root) { return folderProcesses::isNamedIn(command, root); };
			if(worksInside || std::any_of(roots.begin(), roots.end(), isNamed)) tied.push_back({pid, command, folder});
		}
		if(tied.empty()) return tied;
		const Pids ownLine = procTable::ownLine();
		const long long rootPid = callSession::rootPid();
		std::erase_if(tied, [&](const tiedProcess& process) {
			return holdsPid(ownLine, process.pid) || process.pid == rootPid || procTable::isBeneath(process.pid, rootPid);
		});
		return tied;
	}

	// How many leading words every command line shares; 0 when one of them holds no word past those.
	std::size_t sharedWords(const std::vector<Strings>& lines) {
		const Strings& first = lines[0];
		std::size_t shared = first.size();
		std::size_t shortest = first.size();
		for(const Strings& line : lines) {
			const auto differing = std::mismatch(first.begin(), first.end(), line.begin(), line.end()).first;
			shared = std::min(shared, static_cast<std::size_t>(differing - first.begin()));
			shortest = std::min(shortest, line.size());
		}
		if(shared == shortest) return 0;
		return shared;
	}
}

bool folderProcesses::isNamedIn(const std::string& command, const std::string& folder) {
	return regex::matches("~" + PATH_START + regex::quoted(folder) + PATH_END + "~", command);
}

std::string folderProcesses::note(const Strings& folders) {
	if(!procTable::isHere()) return "";
	const Strings roots = realFolders(folders);
	if(roots.empty()) return "";
	const std::vector<tiedProcess> tied = tiedTo(roots);
	if(tied.empty()) return "";
	std::vector<Strings> lines;
	for(const tiedProcess& process : tied) lines.push_back(text::split(" ", process.command));
	const std::size_t shared = sharedWords(lines);
	Strings shown;
	for(std::size_t index = 0; index < std::min(SHOWN, tied.size()); index++) {
		const Strings& words = lines[index];
		std::string command = text::join(" ", Strings(words.begin() + static_cast<std::ptrdiff_t>(shared), words.end()));
		if(shared > 0) command = "… " + command;
		const std::string folder = shownPath::of(tied[index].folder.value_or("?"));
		shown.push_back("pid " + std::to_string(tied[index].pid) + " in " + folder + ": "
			+ utf8Text::clipped(command, procTable::CLIP));
	}
	if(tied.size() > SHOWN) shown.push_back(std::to_string(tied.size() - SHOWN) + " more");
	Strings named;
	for(const std::string& root : roots) named.push_back(shownPath::of(root));
	return quantity::of(tied.size(), "running process", "running processes")
		+ ", outside this session, work in or name " + text::join(", ", named) + ": " + text::join(", ", shown)
		+ toolMentions::advice("; ft_env pid=" + std::to_string(tied[0].pid) + " shows the environment of one");
}
