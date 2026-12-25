#pragma once
#include "files.h"
#include "json.h"
#include "process.h"
#include "programAnswer.h"
#include "startedProgram.h"
#include "testCase.h"
#include "testEnvironment.h"

#include <algorithm>
#include <string>
#include <vector>

// A project, a home and a program `claude` of a test's own, which speaks as the real one does in lines of JSON and
// plays the turns it is given; no test starts the real one. Of a turn it takes these fields, all optional:
//   says     the answer
//   cost     what the turn costs, 0.5 without it
//   writes   {"file": "content"}, each written by ft_write through the server of --mcp-config, then followed by the
//            hook of --settings
//   calls    [["ft_exec", {...}], ...], tools called through that server
//   server   what the first event says of that server, "connected" without it
//   raw      lines it prints first
//   starts   a shell command it leaves running in a session of its own
//   result   fields that take the place of those of the result
//   exits    it ends with this exit code in the middle of the turn
//   hangs    it never answers
class loopHome {
public:
	explicit loopHome(testCase& test) : test(test), project(test.pathOf("project")) {
		for(const char* folder : {"home", "project", "log", "temporary"}) test.makeFolder(folder);
		test.write("programs/claude", CLAUDE, 0755);
		testEnvironment::set("PATH", test.pathOf("programs") + ":" + process::environmentValue("PATH"));
		testEnvironment::set("HOME", test.pathOf("home"));
		testEnvironment::set("TMPDIR", test.pathOf("temporary"));
		testEnvironment::set("FAKE_FOLDER", test.pathOf("log"));
		for(const char* name : {"XDG_CONFIG_HOME", "XDG_STATE_HOME", "ANTHROPIC_API_KEY"}) testEnvironment::unset(name);
	}

	const std::string& projectFolder() const { return project; }

	void plays(const std::vector<Json>& turns) const {
		Json plan = Json::list();
		for(const Json& turn : turns) plan.push(turn);
		test.write("log/plan", plan.plain());
	}

	// The options stand before the task, and the project is the folder it is started in.
	Strings command(const Strings& options, const std::string& task = "do the task") const {
		Strings words = options;
		words.insert(words.begin(), builtPrograms::path("codeloop"));
		words.push_back(task);
		return words;
	}

	programAnswer run(const Strings& options, const std::string& task = "do the task") const {
		return programAnswer::of(command(options, task), {.folder = project});
	}

	// What it was sent, by turn.
	Strings messages() const { return linesOf("log/messages"); }
	// What the hook told it after each of its edits, and what the tools answered.
	Strings hookWords() const { return linesOf("log/hooks"); }
	Strings toolAnswers() const { return linesOf("log/tools"); }
	Json argumentsGiven() const { return Json::parse(test.read("log/arguments")).value; }
	std::string environmentGiven(const std::string& name) const {
		return Json::parse(test.read("log/environment")).value[name].text();
	}
	// The value of an option it was started with.
	std::string optionGiven(const std::string& name) const { return optionIn(argumentsGiven().texts(), name); }

	static std::string optionIn(const Strings& words, const std::string& name) {
		const auto found = std::ranges::find(words, name);
		if(found == words.end() || found + 1 == words.end()) return "no " + name;
		return *(found + 1);
	}

	static std::string lastLine(const programAnswer& answer) {
		return text::split("\n", text::trimRight(answer.output)).back();
	}

	// The transcript the last line names, an entry a line.
	std::vector<Json> transcriptOf(const programAnswer& answer) const {
		const std::string named = lastLine(answer);
		const std::string path = named.substr(named.rfind(' ') + 1);
		std::vector<Json> entries;
		for(const std::string& line : text::split("\n", text::trimRight(files::read(path).value_or("")))) {
			entries.push_back(Json::parse(line).value);
		}
		return entries;
	}

	// What codeloop itself wrote there, by the name of the event.
	static Strings eventsIn(const std::vector<Json>& entries) {
		Strings events;
		for(const Json& entry : entries) {
			if(entry["type"] == "codeloop") events.push_back(entry["event"].text());
		}
		return events;
	}

	void leavesNoFile(const std::string& label) const {
		const Strings left = files::names(test.pathOf("temporary")).value_or(Strings{"?"});
		test.check(label, left.empty(), text::join(" ", left));
	}

private:
	static constexpr const char* CLAUDE = R"PYTHON(#!/usr/bin/env python3
import json, os, subprocess, sys, time

folder = os.environ["FAKE_FOLDER"]

def note(name, value):
	with open(folder + "/" + name, "a") as file:
		file.write(json.dumps(value) + "\n")

def option(name):
	return sys.argv[sys.argv.index(name) + 1]

def say(event):
	print(json.dumps(event), flush=True)

def runHook(name, given, answer):
	for entry in json.loads(option("--settings"))["hooks"]["PostToolUse"]:
		if "mcp__ftmcp__" + name not in entry["matcher"].split("|"):
			continue
		payload = {"session_id": "s", "cwd": os.getcwd(), "hook_event_name": "PostToolUse",
			"tool_name": "mcp__ftmcp__" + name, "tool_input": given, "tool_response": answer["content"]}
		ran = subprocess.run(entry["hooks"][0]["command"], shell=True, input=json.dumps(payload), text=True,
			stdout=subprocess.PIPE)
		output = json.loads(ran.stdout or "{}").get("hookSpecificOutput", {})
		note("hooks", output.get("additionalContext", "exit " + str(ran.returncode)))

class Server:
	calls = 0

	def __init__(self):
		named = json.loads(option("--mcp-config"))["mcpServers"]["ftmcp"]
		self.process = subprocess.Popen([named["command"]] + named["args"], text=True,
			env={**os.environ, **named.get("env", {})}, stdin=subprocess.PIPE, stdout=subprocess.PIPE)

	def ask(self, method, parameters):
		self.process.stdin.write(json.dumps({"jsonrpc": "2.0", "id": 1, "method": method, "params": parameters}) + "\n")
		self.process.stdin.flush()
		return json.loads(self.process.stdout.readline())["result"]

	def call(self, name, given):
		self.calls += 1
		id = "toolu_" + str(self.calls)
		say({"type": "assistant", "message": {"content": [
			{"type": "tool_use", "id": id, "name": "mcp__ftmcp__" + name}]}})
		answer = self.ask("tools/call", {"name": name, "arguments": given})
		say({"type": "user", "message": {"content": [{"type": "tool_result", "tool_use_id": id,
			"content": answer["content"], "is_error": answer.get("isError", False)}]}})
		note("tools", answer["content"][0]["text"])
		runHook(name, given, answer)

server = None
with open(folder + "/arguments", "w") as file:
	json.dump(sys.argv[1:], file)
with open(folder + "/environment", "w") as file:
	json.dump(dict(os.environ), file)
total = 0
turns = json.load(open(folder + "/plan"))
for line in sys.stdin:
	note("messages", json.loads(line)["message"]["content"])
	turn = turns.pop(0)
	status = turn.get("server", "connected")
	say({"type": "system", "subtype": "init", "mcp_servers": [{"name": "ftmcp", "status": status}]})
	for raw in turn.get("raw", []):
		print(raw, flush=True)
	if "starts" in turn:
		subprocess.Popen(turn["starts"], shell=True, start_new_session=True)
	calls = [["ft_write", {"file": name, "content": content, "force": True}]
		for name, content in turn.get("writes", {}).items()]
	for name, given in calls + turn.get("calls", []):
		server = server or Server()
		server.call(name, given)
	if "exits" in turn:
		print("something broke", file=sys.stderr)
		sys.exit(turn["exits"])
	if "hangs" in turn:
		note("hanging", os.getpid())
		time.sleep(600)
	total += turn.get("cost", 0.5)
	say({"type": "result", "subtype": "success", "is_error": False, "result": turn.get("says", "done"),
		"total_cost_usd": total, **turn.get("result", {})})
)PYTHON";

	testCase& test;
	std::string project;

	Strings linesOf(const std::string& name) const {
		Strings lines;
		for(const std::string& line : text::split("\n", text::trimRight(test.read(name)))) {
			if(!line.empty()) lines.push_back(Json::parse(line).value.text());
		}
		return lines;
	}
};
