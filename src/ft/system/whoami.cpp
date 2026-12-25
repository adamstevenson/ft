#include "argParser.h"
#include "commands.h"
#include "fail.h"
#include "fileAttributes.h"
#include "ftReport.h"
#include "process.h"
#include "regex.h"

#include <algorithm>
#include <pwd.h>
#include <sys/stat.h>
#include <unistd.h>

namespace {
	const Strings DEFAULT_TOOLS = {"php", "node", "npm", "git", "curl", "jq", "mysql", "docker"};
	const std::string BETWEEN_NAMES = "~[\\s,]+~";
	constexpr double SUDO_SECONDS = 5;

	struct account {
		std::string name;
		std::string home;
		std::string shell;
	};

	account ownAccount() {
		const struct passwd* entry = ::getpwuid(::geteuid());
		if(entry != nullptr) return {entry->pw_name, entry->pw_dir, entry->pw_shell};
		return {"uid " + std::to_string(::geteuid()), process::environmentValue("HOME"), "?"};
	}

	// The names of the groups this call runs in, its main one first.
	Strings groupNames() {
		std::vector<gid_t> ids(static_cast<std::size_t>(std::max(0, ::getgroups(0, nullptr))));
		ids.resize(static_cast<std::size_t>(std::max(0, ::getgroups(static_cast<int>(ids.size()), ids.data()))));
		const gid_t main = ::getegid();
		Strings names = {fileAttributes::groupName(main)};
		for(const gid_t id : ids) {
			if(id != main) names.push_back(fileAttributes::groupName(id));
		}
		return names;
	}

	void printIdentity(const account& account) {
		const Strings groups = groupNames();
		const std::string uid = std::to_string(::geteuid());
		const std::string gid = std::to_string(::getegid());
		ftReport::verdict(account.name + ": uid " + uid + ", gid " + gid + " (" + groups[0] + "), groups "
			+ text::join(", ", groups));
		ftReport::row("",
			"user\t" + account.name + "\nuid\t" + uid + "\ngid\t" + gid + "\ngroups\t" + text::join(",", groups) + "\n");
	}

	// Reading the umask takes setting it.
	mode_t currentUmask() {
		const mode_t mask = ::umask(0);
		::umask(mask);
		return mask;
	}

	// The nine letters: rw-r--r--.
	std::string lettersOf(mode_t mode) {
		return fileAttributes::permissions(mode).substr(0, 9);
	}

	// "home /home/x, shell /bin/bash, umask 0022 (new files rw-r--r--, folders rwxr-xr-x)"
	void printHome(const account& account) {
		const mode_t mask = currentUmask();
		const std::string umask = text::format("%04o", static_cast<unsigned>(mask));
		const std::string variable = process::environmentValue("HOME");
		std::string home = account.home;
		if(!variable.empty() && variable != home) home += " (HOME says " + variable + ")";
		ftReport::row("home " + home + ", shell " + account.shell + ", umask " + umask
			+ " (new files " + lettersOf(0666 & ~mask) + ", folders "
			+ lettersOf(0777 & ~mask) + ")\n",
				"home\t" + account.home + "\nshell\t" + account.shell + "\numask\t" + umask + "\n");
	}

	// sudo -n never prompts: it fails at once when a password would be needed.
	std::string sudoWords() {
		const std::string sudo = process::find("sudo");
		if(sudo.empty()) return "not installed";
		const process::result result = process::run({.command = {sudo, "-n", "true"}, .timeout = SUDO_SECONDS});
		if(result.exit == 0) return "works without a password (sudo -n true succeeded)";
		return "does not work without a password: " + text::split("\n", text::trim(result.errors + result.output), 2)[0];
	}

	// The programs asked for, one by one: a text such as "git,php" names several, unless a program has that very name.
	Strings programsIn(const Strings& given) {
		Strings programs;
		for(const std::string& words : given) {
			if(!process::find(words).empty()) {
				programs.push_back(words);
				continue;
			}
			for(const std::string& program : regex::split(BETWEEN_NAMES, words)) {
				if(!program.empty()) programs.push_back(program);
			}
		}
		return programs;
	}

	void printTools(const Strings& tools) {
		Strings found;
		Strings missing;
		std::string record;
		for(const std::string& tool : tools) {
			const std::string path = process::find(tool);
			record += "path:" + tool + "\t" + path + "\n";
			if(path.empty()) {
				missing.push_back(tool);
			} else {
				found.push_back(tool + " " + path);
			}
		}
		std::string shown = "on PATH: none of them";
		if(!found.empty()) shown = "on PATH: " + text::join(", ", found);
		if(!missing.empty()) shown += "\nmissing: " + text::join(", ", missing);
		ftReport::row(shown + "\n", record);
	}

	// Who this call runs as and what it may do: the account, its groups, umask, sudo without a password, and where
	// the usual programs are.
	class whoamiCommand : public ftCommand {
	public:
		std::string name() const override;
		std::string summary() const override;
		std::string helpText() const override;
		Json spec() const override;
		int run(const Strings& arguments) override;
	};
}

commands::Made commands::whoami() {
	return std::make_unique<whoamiCommand>();
}

std::string whoamiCommand::name() const {
	return "whoami";
}

std::string whoamiCommand::summary() const {
	return "user, ids, groups, home, shell, umask, sudo, and which tools are on PATH";
}

std::string whoamiCommand::helpText() const {
	return "usage: ft whoami [tool...]\n\n"
		"Prints the user this call runs as with uid, gid and groups, home, shell, the umask with\n"
		"the permissions it gives new files and folders, whether `sudo -n true` works without a\n"
		"password, and where each tool named is on PATH (default: " + text::join(" ", DEFAULT_TOOLS) + ").\n\n"
		+ argParser::optionsHelp(spec());
}

Json whoamiCommand::spec() const {
	return Json::object({
		{"tool", "whoami"},
		{"base", false},
		{"input", nullptr},
		{"data", "key, value"},
		{"examples", Json::list({Json::object({{"args", Json::list({"php"})}, {"expect", "result"}})})},
		{"description", "Who this runs as (id, umask, sudo -n, which): "
			"user, groups, home, shell, umask, passwordless sudo, and where each "
			"of tools is on PATH."},
		{"params", Json::object({
			{"tools", Json::object({{"type", "array"}, {"cli", "positional"}, {"description", "Programs to look for on PATH"},
				{"whenTrue", DEFAULT_TOOLS}})},
		})},
		{"records", true},
	});
}

int whoamiCommand::run(const Strings& arguments) {
	Strings tools = programsIn(argParser::parseSpec(spec(), arguments).positional);
	if(tools.empty()) tools = DEFAULT_TOOLS;
	const account account = ownAccount();
	printIdentity(account);
	printHome(account);
	const std::string sudo = sudoWords();
	ftReport::row("sudo: " + sudo + "\n", "sudo\t" + sudo + "\n");
	printTools(tools);
	return FT_OK;
}
