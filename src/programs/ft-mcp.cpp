// ft-mcp: the ft tools as an MCP server over stdio. Claude Code starts one per session and speaks to it
// through its stdin and stdout, so it needs no token: only a process already running as the user can reach its pipes.
// Register it with Claude Code, by the path it is installed at:
//   claude mcp add --scope user ftmcp -- ~/.local/bin/ft-mcp
// With --sandbox it holds itself and all it starts to one folder; docs/SANDBOX.md has the options.
#include "clientMessage.h"
#include "clientRequests.h"
#include "dispatcher.h"
#include "fail.h"
#include "fileFormats.h"
#include "files.h"
#include "ftSettings.h"
#include "gitChange.h"
#include "jobWatcher.h"
#include "jsonRpc.h"
#include "process.h"
#include "procTable.h"
#include "programVersion.h"
#include "servedInstructions.h"
#include "servedTools.h"
#include "serverSandbox.h"
#include "settingsFile.h"
#include "toolGroups.h"
#include "toolMentions.h"

#include <cstdlib>
#include <iostream>
#include <mutex>
#include <unistd.h>
#ifdef __GLIBC__
#include <malloc.h>
#endif

namespace {
	const std::string SETTINGS_VARIABLE = "FT_CONFIG";

	std::string usage() {
		return "ft-mcp: the ft tools for a model, as an MCP server on stdin and stdout. An MCP client starts it; for "
			"Claude\nCode it is registered once:\n\n"
			"  claude mcp add --scope user ftmcp -- " + text::shellWord(process::ownPath()) + "\n\n"
			"  ft-mcp            serves until stdin closes\n"
			"  ft-mcp --sandbox [<folder>] [--read <path>]... [--write <path>]... [--network]\n"
			"                    does so held to one folder, the current one without a name\n"
			"  ft-mcp --version  prints the version\n"
			"  ft-mcp --help     prints this\n\n"
			"\"ft tools\" shows which tools it offers and turns them on and off.\n";
	}

	// What a person asks of it, in place of a client; '' for the options of a server.
	std::string answerToPerson(const Strings& arguments) {
		if(arguments == Strings{"--version"}) return "ft-mcp " + programVersion::text() + "\n";
		if(arguments.size() == 1 && text::isOneOf(arguments[0], {"--help", "-h", "help"})) return usage();
		return "";
	}

	// Several threads send. Text that is not UTF-8 (a Latin-1 file read whole) is replaced: a reply that cannot be encoded is
	// one the client waits on.
	void send(const Json& reply) {
		static std::mutex oneAtATime;
		const std::optional<std::string> line =
			reply.encoded({.bareSlashes = true, .bareUnicode = true, .replacesInvalid = true});
		const std::lock_guard<std::mutex> lock(oneAtATime);
		console::outNow(line.value_or("") + "\n");
	}

	// Gives the memory of a large message back to the system, which the C library otherwise keeps. Once a large block
	// is freed, it also keeps every later one of up to that size, until it is told a limit. That is told only here, as
	// calls that read large files take up to a quarter longer with it.
	void releaseMemory() {
#ifdef __GLIBC__
		::mallopt(M_MMAP_THRESHOLD, clientMessage::LARGE_LINE);
		::malloc_trim(0);
#endif
	}

	// The sandbox changes the current folder, and the programs a server starts run in others, so a relative path of the
	// settings file is made absolute while the folder is still the one the user meant.
	void nameSettingsFromHere() {
		const std::string named = settingsFile::expanded(process::environmentValue(SETTINGS_VARIABLE));
		if(named.empty() || text::startsWith(named, "/")) return;
		const std::string folder = files::currentFolder();
		if(folder.empty()) {
			fail(SETTINGS_VARIABLE + " names " + named + ", a relative path, and the current folder is gone");
		}
		const std::string path = text::trimRight(folder, "/") + "/" + named;
		if(::setenv(SETTINGS_VARIABLE.c_str(), path.c_str(), 1) != 0) {
			files::setSystemProblem();
			fail("cannot set " + SETTINGS_VARIABLE + " to " + path + ": " + files::lastProblem());
		}
	}

	// Without the file that is named every tool would be on, those too that the user turned off in it.
	void refuseMissingSettings() {
		if(process::environmentValue(SETTINGS_VARIABLE).empty() || settingsFile::isThere()) return;
		settingsFile::refuse(SETTINGS_VARIABLE + " names it, and there is no such file");
	}

	// The user's settings hold for as long as the server runs: they are read once, before anything is said.
	void applySettings(const serverSandbox& around) {
		refuseMissingSettings();
		const ftSettings& settings = ftSettings::current();
		Strings leftOut = servedTools::leftOutBy(settings);
		const Strings useless = around.uselessTools();
		leftOut.insert(leftOut.end(), useless.begin(), useless.end());
		toolMentions::hide(leftOut);
		const bool isRelayGone = settings.isOn(toolGroups::RELAYED) && !settings.serves(toolGroups::RELAYED);
		if(around.isAsked() || settings.relay().empty() || !isRelayGone) return;
		console::err("ft-mcp: ft_rs is not served, as its relay, " + settings.relay() + ", is not there or cannot be run\n");
	}

	// A client that gets no answer to initialize shows its user no more than that the server went away, so the reason the
	// server does not start is the answer to the first request.
	void answerWith(const std::string& reason) {
		std::string line;
		if(!std::getline(std::cin, line)) return;
		send(jsonRpc::error(clientMessage::of(line).request["id"], jsonRpc::INTERNAL_ERROR,
			"ft-mcp does not start: " + reason));
	}

	// Makes, while there is one thread, the tables that both the threads of the server and a copy of it use. A copy made
	// while another thread is at one of them would wait for that thread, which it does not have, for ever.
	void makeSharedTables() {
		fileFormats::of("a.php", "");
		fileFormats::of("a.unknown", "");
		gitChange::word('M');
		gitChange::conflict("UU");
		procTable::withoutCommand(::getpid());
	}

	// One message per line on stdin, one reply line per request on stdout, until stdin closes; none for a call the client
	// takes back. stdout carries nothing else.
	void serve(const serverSandbox& around) {
		process::endWithReader(procTable::signalTree);
		const toolTable tools = servedTools::table();
		dispatcher dispatcher(tools, around.instructions() + servedInstructions::text(tools), files::currentFolder());
		makeSharedTables();
		clientRequests requests(callOrder(tools, files::currentFolder()),
			{.reply = [&dispatcher](const Json& request) { return dispatcher.reply(request); }, .send = send,
				.releaseMemory = releaseMemory});
		requests.serve();
	}

	int refuseToStart(const std::string& reason) {
		console::err("ft-mcp: " + reason + "\n");
		// A person has read it by now, and sends no request that could be answered.
		if(!::isatty(STDIN_FILENO)) answerWith(reason);
		return FT_ERROR;
	}

	int serveSettled(const serverSandbox& around) {
		const std::optional<ftError> settingsFailure = failureOf([&]() { applySettings(around); });
		if(settingsFailure) return refuseToStart(settingsFailure->message);
		const std::optional<ftError> failure = failureOf([&]() { serve(around); });
		if(!failure) return FT_OK;
		console::err("ft-mcp: " + failure->message + "\n");
		return FT_ERROR;
	}

	// What the server starts of its own: itself, as the watcher of a job, and ft-full beside it.
	sandbox::walls withOwnPrograms(sandbox::walls walls) {
		for(const std::string& program : {process::ownPath(), files::folderOf(process::ownPath()) + "/ft-full"}) {
			if(files::isFile(program)) walls.readable.push_back(program);
		}
		return walls;
	}

	int serveConfined(const serverSandbox& around) {
		for(const std::string& gap : sandbox::gaps()) console::err("ft-mcp: " + gap + "\n");
		return sandbox::supervise([&](const std::string& temporaryFolder) {
			const std::optional<ftError> failure =
				failureOf([&]() { sandbox::confine(withOwnPrograms(around.walls()), temporaryFolder); });
			if(failure) return refuseToStart(failure->message);
			return serveSettled(around);
		});
	}

	int serveAs(const serverSandbox& around) {
		if(around.isAsked()) return serveConfined(around);
		return serveSettled(around);
	}
}

int main(int count, char** values) {
	process::begin(values[0]);
	const Strings arguments(values + 1, values + count);
	if(arguments.size() == 2 && arguments[0] == jobWatcher::ARGUMENT) return jobWatcher::watch(arguments[1]);
	const std::string answer = answerToPerson(arguments);
	if(!answer.empty()) {
		console::out(answer);
		return console::finish("ft-mcp", FT_OK);
	}
	if(::isatty(STDIN_FILENO)) {
		console::err("ft-mcp waits for an MCP client on stdin. Ctrl-D ends it, and ft-mcp --help says what it is.\n");
	}
	int exit = FT_OK;
	const std::optional<ftError> failure = failureOf([&]() {
		const serverSandbox around = serverSandbox::of(arguments);
		nameSettingsFromHere();
		exit = serveAs(around);
	});
	if(failure) return refuseToStart(failure->message);
	return exit;
}
