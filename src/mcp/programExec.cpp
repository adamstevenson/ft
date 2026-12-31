#include "programTools.h"

#include "cappedRun.h"
#include "fail.h"
#include "files.h"
#include "ftSettings.h"
#include "givenPath.h"
#include "givenValue.h"
#include "orderedMap.h"
#include "process.h"
#include "programRuns.h"
#include "regex.h"
#include "routedCalls.h"
#include "shellWords.h"
#include "stepInput.h"
#include "toolMentions.h"

#include <algorithm>

namespace {
	// Programs ft_exec runs everywhere. A user adds those of one machine in the settings, exec.programs.
	const Strings ALLOWED = {"node", "npm", "npx", "python3", "composer", "make", "curl", "jq", "diff", "cmp",
		"sort", "uniq", "comm", "tr", "date", "df", "du", "which", "md5sum", "sha256sum"};
	const Strings COMPRESSING = {"ft_archive: action=\"create\" archive=\"a.log.xz\" paths=[\"a.log\"] compresses "
		"one file, action=\"extract\" writes it back", "ft_show reads a compressed file as it is", "ft_grep searches one so"};
	const Strings READING_COMPRESSED = {"ft_show, which reads a compressed file decompressed",
		"ft_grep, which searches one so", "ft_archive for a .tar.gz"};
	// Programs refused because ft tools do the job, with what to use, each tool by itself.
	const orderedMap<std::string, Strings> ROUTES = {
		{"cat", {"ft_show"}}, {"head", {"ft_show with start and end"}}, {"tail", {"ft_show with last"}},
		{"sed", {"ft_show to read", "ft_batch to edit"}}, {"awk", {"ft_stats for numbers", "ft_tally to count values"}},
		{"cut", {"ft_show with clip", "ft_grep with only_matching"}},
		{"grep", {"ft_grep"}}, {"egrep", {"ft_grep"}}, {"rg", {"ft_grep"}}, {"find", {"ft_find"}}, {"ls", {"ft_ls"}},
		{"wc", {"ft_ls with lines=true"}},
		{"ps", {"ft_ps"}}, {"pgrep", {"ft_ps"}}, {"php", {"ft_run"}}, {"git", {"ft_git"}},
		{"rm", {"ft_rm for one file; ask the user before removing more"}}, {"perl", {"ft_batch"}}, {"tee", {"ft_write"}},
		{"xargs", {"ft_pipe with pipe:\"files\""}},
		{"kill", {"ft_kill, which never signals itself or the session"}}, {"pkill", {"ft_kill with pattern"}},
		{"killall", {"ft_kill with pattern"}}, {"sleep", {"ft_wait for the condition you are waiting on"}},
		{"ss", {"ft_port"}}, {"netstat", {"ft_port"}},
		{"lsof", {"ft_port for sockets", "ft_ps holding= or deleted= for open files"}},
		{"mv", {"ft_mv"}}, {"cp", {"ft_cp"}}, {"mkdir", {"ft_mkdir"}}, {"stat", {"ft_stat"}},
		{"env", {"ft_env, which masks secret values"}}, {"printenv", {"ft_env, which masks secret values"}},
		{"pstree", {"ft_ps with tree"}}, {"free", {"ft_mem"}}, {"uname", {"ft_sys"}}, {"uptime", {"ft_sys"}},
		{"id", {"ft_whoami"}}, {"whoami", {"ft_whoami"}},
		{"tar", {"ft_archive: create, list (like tar tvf), read one member, compare two archives, extract; "
			".tar.gz/.xz/.bz2/.zst too"}},
		{"unzip", {"ft_archive: action=\"list\", action=\"read\" member=\"f\" (like unzip -p), action=\"extract\""}},
		{"zip", {"ft_archive with action=\"create\" and an archive named .zip"}},
		{"gzip", COMPRESSING}, {"xz", COMPRESSING}, {"bzip2", COMPRESSING}, {"zstd", COMPRESSING}, {"lz4", COMPRESSING},
		{"brotli", COMPRESSING}, {"gunzip", COMPRESSING}, {"unxz", COMPRESSING}, {"bunzip2", COMPRESSING},
		{"unzstd", COMPRESSING}, {"zcat", READING_COMPRESSED}, {"xzcat", READING_COMPRESSED},
		{"bzcat", READING_COMPRESSED}, {"zstdcat", READING_COMPRESSED},
		{"nc", {"ft_reach: target=\"host:port\" for TCP, udp=true payload=\"...\" for UDP"}},
		{"ncat", {"ft_reach, udp=true for UDP"}},
		{"netcat", {"ft_reach, udp=true for UDP"}}, {"telnet", {"ft_reach target=\"host:port\""}},
	};
	const std::string EXEC = "ft_exec";
	const std::string PHP = "php";
	const std::string CURL = "curl";
	const Strings SHELLS = {"sh", "bash", "zsh", "dash"};
	// Programs that change things beyond the project, reach other machines, print secrets or spend money; a person
	// decides on those. mv, cp and the kill family are left out: ROUTES sends them to their ft tools first. Like the name
	// check, this keeps a session to known tools; it is no boundary, since node, python3, make and npm run any code and
	// sort -o or uniq IN OUT write files.
	const Strings UNSAFE = {"sudo", "su", "ssh", "scp", "rsync", "chmod", "chown",
		"ln", "dd", "mount", "shutdown", "reboot", "crontab", "claude"};
	// The curl options ft_exec takes, all of which only read; any other option is refused, since curl has many
	// ways to send data or write a file (-o, -D, -c, --trace, ...) and a list of those would miss the next one. Short
	// options may be clustered (-sSL); a value goes in its own argument (-m 5, -H "Accept: x").
	const std::string CURL_LETTERS = "[sSLIivkfGmAeuHbwrx46]";
	const std::string CURL_READ_SHORT = "~^-" + CURL_LETTERS + "+$~";
	const Strings CURL_READ_LONG = {"silent", "show-error", "location", "head", "include", "verbose", "insecure", "fail",
		"header", "max-time", "connect-timeout", "user-agent", "referer", "user", "compressed", "http1.0", "http1.1",
		"http2", "ipv4", "ipv6", "write-out", "proxy", "noproxy", "range", "cookie", "retry", "retry-delay", "resolve",
		"cacert", "url", "get", "max-redirs", "no-progress-meter", "path-as-is", "raw"};
	// -o, alone or after the letters above, whose file is the next word.
	const std::string CURL_OUTPUT = "~^(?:-" + CURL_LETTERS + "*o|--output)$~";
	const std::string NO_FILE = "/dev/null";
	// -w, whose format is the next word. From curl 8.3 on a format writes a file by %output{name}, and one read from a
	// file (@name) may hold that too.
	const std::string CURL_FORMAT = "~^(?:-" + CURL_LETTERS + "*w|--write-out)$~";
	const std::string CURL_FORMAT_FILE = "%output{";
	// The options that send what is in a file named after an @, and -b, which also takes a word without = for a file,
	// one in its own word too: -bname.
	const std::string CURL_SENT = "~^(?:-" + CURL_LETTERS + "*[Hb]|--header|--cookie|--url)$~";
	const std::string CURL_COOKIE = "~^(?:-" + CURL_LETTERS + "*b|--cookie)$~";
	const std::string CURL_COOKIE_FILE = "~^-[sSLIivkfG46]*b[^=]+$~";
	const Strings CURL_PROTOCOLS = {"--proto", "=http,https,ftp,ftps,file"};

	// The ready call where the arguments are simple, else the tools and what they take; '' when none of them is served.
	std::string routeFor(const std::string& name, const Strings& arguments) {
		const std::string call = toolMentions::advice(routedCalls::callFor(name, arguments));
		if(!call.empty()) return call;
		return toolMentions::advice("", "; ", ROUTES.get(name));
	}

	[[noreturn]] void refuseRouted(const std::string& tool, const std::string& name, const std::string& route) {
		if(route.empty()) fail(tool + " does not run " + name + ". If it is needed, ask the user to run it");
		fail(tool + ": " + name + " has an ft tool: use " + route);
	}

	void checkProgram(const std::string& tool, const std::string& name, const Strings& arguments) {
		if(text::isOneOf(name, programExec::programs())) return;
		if(ROUTES.has(name)) refuseRouted(tool, name, routeFor(name, arguments));
		if(text::isOneOf(name, SHELLS)) {
			fail(tool + " does not run " + name + programExec::shellRoutes(": ")
				+ ". A script only a shell can run: ask the user to run it");
		}
		if(text::isOneOf(name, UNSAFE)) {
			fail(tool + " does not run " + name + ": it can change things beyond the project, reach other machines, "
				"print secrets or spend money. If it is needed, ask the user to run it");
		}
		fail(tool + ": " + name + " is not on its list (" + text::join(", ", programExec::programs()) + ")"
			+ toolMentions::advice("; for anything else, ft_run code does it in PHP"));
	}

	bool curlReads(const std::string& option) {
		if(!text::startsWith(option, "--")) return regex::matches(CURL_READ_SHORT, option);
		return text::isOneOf(option.substr(2, option.find('=') - 2), CURL_READ_LONG);
	}

	// curl -o /dev/null writes no file; it is how a request is timed.
	bool discardsBody(const Strings& arguments, std::size_t at) {
		if(at + 1 == arguments.size()) return false;
		return arguments[at + 1] == NO_FILE && regex::matches(CURL_OUTPUT, arguments[at]);
	}

	struct curlOption {
		std::string name;
		std::string value;
	};

	// The option whose value the word at a place is, or holds after its =.
	curlOption curlOptionAt(const Strings& arguments, std::size_t at) {
		const std::string& argument = arguments[at];
		const std::size_t equals = argument.find('=');
		if(text::startsWith(argument, "--") && equals != text::npos) {
			return {argument.substr(0, equals), argument.substr(equals + 1)};
		}
		if(at == 0) return {"", argument};
		return {arguments[at - 1], argument};
	}

	bool formatMayWrite(const Strings& arguments, std::size_t at) {
		if(text::contains(arguments[at], CURL_FORMAT_FILE)) return true;
		const curlOption option = curlOptionAt(arguments, at);
		return text::startsWith(option.value, "@") && regex::matches(CURL_FORMAT, option.name);
	}

	bool sendsFile(const Strings& arguments, std::size_t at) {
		if(regex::matches(CURL_COOKIE_FILE, arguments[at])) return true;
		const curlOption option = curlOptionAt(arguments, at);
		if(text::startsWith(option.value, "@")) return regex::matches(CURL_SENT, option.name);
		const bool isFileName = !option.value.empty() && !text::contains(option.value, "=");
		return isFileName && regex::matches(CURL_COOKIE, option.name);
	}

	void checkCurl(const std::string& tool, const Strings& arguments) {
		const std::size_t count = arguments.size();
		for(std::size_t at = 0; at < count; at++) {
			const std::string& argument = arguments[at];
			if(formatMayWrite(arguments, at)) {
				fail(tool + ": curl " + argument + " is refused: a -w format with " + CURL_FORMAT_FILE + "name} writes a file, "
					"and one read from a file may hold that; give the format itself, without it");
			}
			if(sendsFile(arguments, at)) {
				fail(tool + ": curl " + argument + " is refused: it sends what is in a file; give the header, the cookie "
					"as name=value, or the URL itself");
			}
			if(!text::startsWith(argument, "-") || curlReads(argument) || discardsBody(arguments, at)) continue;
			fail(tool + ": curl " + argument + " is not among the options its curl takes, which only read "
				"(-sSLIivkf, -H, -m, -A, -u, -w, -x, -r, -b and their long forms, and -o /dev/null); one that sends "
				"data or writes a file is refused. Ask the user before sending or writing anywhere");
		}
	}

	// "node x.js 'a b'" as its words; a program whose own path holds a space stays whole.
	Strings wordsOf(const std::string& given, const std::string& base, const std::string& tool) {
		const std::string command = text::trim(given);
		if(command.find_first_of(text::whitespace) == text::npos) return {command};
		if(files::isFile(givenPath::under(base, command))) return {command};
		const shellWords line = shellWords::of(given);
		if(!line.isPlain()) {
			fail(tool + ": command is one program, run without a shell, and " + line.problem()
				+ programExec::shellRoutes(": "));
		}
		const std::string expanded = line.expandedIn(base);
		if(!expanded.empty() && !ROUTES.has(files::nameOf(line.words[0]))) {
			fail(tool + ": command is one program, run without a shell, and only a shell puts paths in the place of " + expanded
				+ ". Name them, or quote it to hand it on as it is");
		}
		return line.words;
	}

	void checkLists(const Strings& line, const std::string& tool) {
		const std::string name = files::nameOf(line[0]);
		const Strings arguments(line.begin() + 1, line.end());
		// ft_run runs the php on PATH alone, so another one has no tool to be sent to.
		if(!text::contains(line[0], "/") || name != PHP) checkProgram(tool, name, arguments);
		if(name == CURL) checkCurl(tool, arguments);
	}

	Strings givenLine(const Json& arguments) {
		const Strings line = programExec::commandLine(arguments, EXEC);
		if(line[0].empty()) fail("ft_exec: command is required, a program name such as npm or jq");
		return line;
	}

	bool isPhpRun(const std::string& program) {
		return program == PHP && !text::isOneOf(PHP, programExec::programs());
	}

	// `php x.php a` and `php -r code` are what ft_run does, so they run as ft_run, with nothing said of it as the
	// reply is the same; any other php invocation (php -l, php -v) is answered with the route.
	Json asPhpRun(const Json& arguments, const Strings& words) {
		if(toolMentions::isHidden("run")) refuseRouted(EXEC, PHP, "");
		Json run = Json::object();
		std::size_t next = 1;
		if(words.size() > 1 && words[0] == "-r") {
			run["code"] = words[1];
			next = 2;
			// php takes one -- as the end of its own options, and ft_run gives it that one.
			if(words.size() > next && words[next] == "--") next++;
		} else if(!words.empty() && text::endsWith(text::lower(words[0]), ".php")) {
			run["file"] = words[0];
		} else {
			fail("ft_exec: php has an ft tool: use ft_run, with file= (a .php file) or code= (inline PHP)");
		}
		run["args"] = Strings(words.begin() + static_cast<std::ptrdiff_t>(next), words.end());
		for(const char* passed : {"base", "stdin", "timeout"}) {
			if(!arguments[passed].isNull()) run[passed] = arguments[passed];
		}
		return run;
	}
}

Strings programExec::programs() {
	Strings programs = ALLOWED;
	givenValue::append(programs, ftSettings::current().programs());
	return givenValue::distinct(programs);
}

std::string programExec::shellRoutes(const std::string& lead) {
	return toolMentions::advice(lead, ", ", {"ft_pipe chains programs (a | b, a; b)", "ft_each loops over items",
		"ft_retry repeats a step until it works", "ft_job runs one in the background", "ft_run code does the rest in PHP"});
}

bool programExec::sendsToOtherTools() {
	return std::ranges::any_of(ROUTES, [](const auto& route) {
		return !toolMentions::advice("", "; ", route.second).empty();
	});
}

Strings programExec::commandLine(const Json& arguments, const std::string& tool) {
	Strings words = givenValue::texts(arguments, "command");
	if(words.size() == 1) words = wordsOf(words[0], givenValue::base(arguments), tool);
	if(words.empty()) words.push_back("");
	words[0] = text::trim(words[0]);
	givenValue::append(words, givenValue::texts(arguments, "args"));
	return words;
}

ftResult programExec::run(const Json& arguments) {
	const Strings line = givenLine(arguments);
	const std::string& program = line[0];
	const Strings words(line.begin() + 1, line.end());
	if(isPhpRun(program)) return phpRun::run(asPhpRun(arguments, words));
	const std::string base = givenValue::base(arguments);
	Strings command = {located(line, base, EXEC)};
	givenValue::append(command, argumentsOf(line));
	if(!text::startsWith(base, "/")) fail("ft_exec: base is required, the absolute directory the program runs in");
	if(!files::isFolder(base)) fail("ft_exec: no such directory: " + base);
	const long long timeout = cappedRun::timeoutIn(arguments);
	const cappedRun::capture capture = cappedRun::of({.tool = EXEC, .command = command, .folder = base,
		.timeout = timeout, .input = stepInput::textOf(arguments)});
	ftResult result = cappedRun::result(cappedRun::statusLine(capture, timeout), capture);
	programRuns::number(result, {.program = base + '\0' + program, .words = line}, arguments);
	return result;
}

std::string programExec::refusal(const Json& arguments) {
	const std::optional<ftError> failure = failureOf([&]() {
		const Strings line = givenLine(arguments);
		if(isPhpRun(line[0])) {
			asPhpRun(arguments, Strings(line.begin() + 1, line.end()));
		} else {
			checkLists(line, EXEC);
		}
	});
	if(!failure) return "";
	return failure->message;
}

Strings programExec::argumentsOf(const Strings& line) {
	Strings arguments;
	if(files::nameOf(line[0]) == CURL) arguments = CURL_PROTOCOLS;
	arguments.insert(arguments.end(), line.begin() + 1, line.end());
	return arguments;
}

bool programExec::isListed(const std::string& program) {
	const std::string name = files::nameOf(program);
	return text::isOneOf(name, programs()) || text::isOneOf(name, SHELLS) || ROUTES.has(name);
}

std::string programExec::located(const Strings& line, const std::string& base, const std::string& tool) {
	checkLists(line, tool);
	const std::string& program = line[0];
	if(text::contains(program, "/")) {
		const std::string file = givenPath::under(base, program);
		if(process::find(file).empty()) fail(tool + ": " + file + " is not there or cannot be run");
		return file;
	}
	const std::string path = process::find(program, base);
	if(path.empty()) fail(tool + ": " + program + " is not installed here (not on PATH)");
	return path;
}
