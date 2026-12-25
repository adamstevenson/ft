#include "serverChecks.h"

#include "files.h"
#include "process.h"
#include "regex.h"
#include "testEnvironment.h"

#include <fcntl.h>
#include <map>
#include <unistd.h>

namespace {
	const std::string PID_FILE = "sleeper";
	const std::string TEMPORARY = "temporary";
	const std::string UNEDITED = "<?php\necho 1;\n";

	std::array<int, 2> openPipe() {
		std::array<int, 2> ends = {-1, -1};
		if(::pipe2(ends.data(), O_CLOEXEC) != 0) return {-1, -1};
		return ends;
	}

	void closeEnd(int& descriptor) {
		if(descriptor >= 0) ::close(descriptor);
		descriptor = -1;
	}
}

startOptions serverChecks::atHome(const testCase& test,
	const std::vector<std::pair<std::string, std::string>>& changes) {
	std::map<std::string, std::string> variables = {{"HOME", test.folder()}};
	for(const std::string& kept : Strings{"PATH", "TMPDIR", "XDG_STATE_HOME"}) {
		variables[kept] = process::environmentValue(kept);
	}
	for(const auto& [name, value] : changes) variables[name] = value;
	Strings environment;
	for(const auto& [name, value] : variables) environment.push_back(name + "=" + value);
	return {.environment = environment};
}

std::string serverChecks::verdictOf(const mcpClient::reply& answer) {
	return regex::replace("~ \\([\\d.]+s, timeout \\d+s\\)$~", "", text::split("\n", answer.text)[0]);
}

Json serverChecks::programCall(const std::string& program, const Strings& arguments) {
	return Json::object({{"command", program}, {"args", arguments}});
}

serverChecks::endlessCalls::endlessCalls(testCase& test) : test(test) {
	test.makeFolder(TEMPORARY);
	test.write("programs/php", "#!/bin/sh\necho $$ > '" + test.pathOf(PID_FILE) + "'\nexec sleep 60\n", 0755);
	test.write("edited.php", UNEDITED);
}

startOptions serverChecks::endlessCalls::options() const {
	return atHome(test, {{"TMPDIR", test.pathOf(TEMPORARY)},
		{"PATH", test.pathOf("programs") + ":" + process::environmentValue("PATH")}});
}

Json serverChecks::endlessCalls::program() const {
	return programCall("python3", {"-c", "import os, subprocess; child = subprocess.Popen([\"sleep\", \"60\"]); "
		"open(\"" + PID_FILE + "\", \"w\").write(str(child.pid)); child.wait()"});
}

Json serverChecks::endlessCalls::edit() const {
	return Json::object({{test.pathOf("edited.php"),
		Json::list({Json::object({{"op", "replace"}, {"anchor", "echo 1;"}, {"with", "echo 2;"}})})}});
}

bool serverChecks::endlessCalls::isEditMade() const {
	return test.read("edited.php") != UNEDITED;
}

void serverChecks::endlessCalls::forgetLast() const {
	files::removeFile(test.pathOf(PID_FILE));
}

pid_t serverChecks::endlessCalls::pid() const {
	return static_cast<pid_t>(text::toInteger(test.read(PID_FILE)));
}

bool serverChecks::endlessCalls::isRunning() const {
	const std::string status = test.read("/proc/" + std::to_string(pid()) + "/stat");
	return !status.empty() && !text::contains(status, ") Z ");
}

bool serverChecks::endlessCalls::comesToRun() const {
	return waitFor([this]() { return isRunning(); });
}

bool serverChecks::endlessCalls::comesToEnd() const {
	return waitFor([this]() { return !isRunning(); });
}

Strings serverChecks::endlessCalls::temporaryFiles() const {
	return files::names(test.pathOf(TEMPORARY)).value_or(Strings{"no folder"});
}

serverChecks::leavingClient::leavingClient(startOptions options)
	: toServer(openPipe()), fromServer(openPipe()),
	program({builtPrograms::path("ft-mcp")}, withPipes(std::move(options))) {
	closeEnd(toServer[0]);
	closeEnd(fromServer[1]);
}

serverChecks::leavingClient::~leavingClient() {
	hangUp();
}

startOptions serverChecks::leavingClient::withPipes(startOptions options) const {
	options.descriptors = {{STDIN_FILENO, toServer[0]}, {STDOUT_FILENO, fromServer[1]}};
	return options;
}

void serverChecks::leavingClient::ask(const std::string& tool, const Json& arguments) const {
	const Json call = Json::object({{"name", tool}, {"arguments", arguments}});
	const std::string line = mcpClient::line(1, "tools/call", call) + "\n";
	// A request of these tests is shorter than what a pipe takes at once.
	[[maybe_unused]] const ssize_t written = ::write(toServer[1], line.data(), line.size());
}

void serverChecks::leavingClient::hangUp() {
	closeEnd(toServer[1]);
	closeEnd(fromServer[0]);
}
