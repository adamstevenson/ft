#include "codeloopCommand.h"

#include "checkHooks.h"
#include "confinement.h"
#include "fail.h"
#include "files.h"
#include "hookProgram.h"
#include "interruption.h"
#include "leftovers.h"
#include "process.h"
#include "spokenProcess.h"
#include "wording.h"
#include "workFolder.h"

namespace {
	// How long ft-mcp may take to say that it is there.
	constexpr double SECONDS_TO_START = 30;
	constexpr std::size_t LONGEST_WORDS = 400;
	constexpr int ENDED_BY_SIGNAL = 128;

	std::string pretty(const Json& value) {
		return value.encoded(Json::PRETTY).value_or("");
	}

	std::string onOneLine(const std::string& words) {
		return utf8Text::clipped(text::replace("\n", " ", text::trim(words)), LONGEST_WORDS);
	}

	std::string greeting() {
		const Json client = Json::object({{"name", "codeloop"}, {"version", "1"}});
		const Json parameters = Json::object({{"protocolVersion", "2025-06-18"}, {"capabilities", Json::object()},
			{"clientInfo", client}});
		const Json request = Json::object({{"jsonrpc", "2.0"}, {"id", 1}, {"method", "initialize"},
			{"params", parameters}});
		return request.plain() + "\n";
	}
}

int codeloopCommand::run(const Strings& arguments) {
	const codeloopCommand command(loopCall::of(arguments));
	if(!command.call.isDry) return command.work();
	command.show();
	return FT_OK;
}

// Exit code 2 would tell Claude Code that the edit is refused, so nothing here ends with it.
int codeloopCommand::runHook(const Strings& arguments) {
	int exitCode = FT_OK;
	const std::optional<ftError> failure = failureOf([&] {
		const loopCall call = loopCall::ofHook(Strings(arguments.begin() + 1, arguments.end()));
		exitCode = confinement::run(call, [&] { return hookProgram::run(*checkHooks::autoCheck(call.check)); });
	});
	if(!failure) return exitCode;
	console::err(failure->message + "\n");
	return FT_ERROR;
}

void codeloopCommand::show() const {
	console::out("The command, which runs in " + call.folder + ":\n" + text::shellLine(claude.words())
		+ "\n\nIts settings:\n" + pretty(claude.settings()) + "\n\nIts MCP servers:\n" + pretty(claude.servers())
		+ "\n\nIts system prompt:\n" + claude.systemPrompt() + "\n\nThe task:\n" + text::trimRight(call.task) + "\n");
}

void codeloopCommand::requireTools(const std::string& temporary) const {
	const std::string errorsPath = temporary + "/ft-mcp.errors";
	spokenProcess server([&] { return claude.becomeServer(temporary); }, errorsPath);
	if(!server.isStarted()) fail("codeloop: ft-mcp does not start: " + files::lastProblem());
	std::string line;
	if(server.send(greeting())) line = server.line(SECONDS_TO_START).value_or("");
	const process::ending ending = server.end();
	const Json answer = Json::parse(line).value;
	if(answer.has("result") || interruption::signal() != 0) return;
	const std::string reason = answer["error"]["message"].text();
	if(!reason.empty()) fail("codeloop: " + reason);
	std::string errors = onOneLine(files::read(errorsPath).value_or(""));
	if(errors.empty()) errors = "it gave no answer; its exit code is " + std::to_string(ending.exit);
	fail("codeloop: ft-mcp does not start: " + errors);
}

int codeloopCommand::work() const {
	if(!interruption::watch()) fail("codeloop: cannot watch for signals: " + files::lastProblem());
	const workFolder temporary;
	requireTools(temporary.path());
	if(interruption::signal() != 0) {
		console::err("codeloop: broken off before the first turn\n");
		return ENDED_BY_SIGNAL + interruption::signal();
	}
	ownTests tests(call, temporary.path());
	transcript log;
	return conclude(workIn(temporary.path(), tests, log), log.path());
}

codingLoop::verdict codeloopCommand::workIn(const std::string& temporary, ownTests& tests, transcript& log) const {
	const leftovers stoppedAtTheEnd;
	console::out("codeloop: works in " + call.folder + "; transcript: " + log.path() + "\n");
	log.addOwn("start", Json::object({{"folder", call.folder}, {"command", claude.words()}}));
	claudeSession session(claude, temporary, log);
	return codingLoop(call, session, tests, log).run();
}

// The transcript comes last, so that a program finds it by the end of the output.
int codeloopCommand::conclude(const codingLoop::verdict& verdict, const std::string& transcriptPath) const {
	const std::string turns = quantity::of(verdict.turns, "turn", "turns");
	std::string cost = text::format("$%.2f", verdict.spent);
	if(!verdict.isWholePrice) cost += " without the last turn";
	console::out("codeloop: " + onOneLine(verdict.words) + "; " + turns + ", " + cost + "; transcript: "
		+ transcriptPath + "\n");
	if(verdict.isDone) return FT_OK;
	if(interruption::signal() != 0) return ENDED_BY_SIGNAL + interruption::signal();
	return FT_ERROR;
}
