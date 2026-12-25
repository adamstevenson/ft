#include "editChecks.h"

#include "files.h"
#include "regex.h"
#include "testEnvironment.h"

#include <unistd.h>

namespace {
	const std::string BOUNDARY = "@@ft-0123456789ab@@";

	std::string contentOrRefusal(const testCase& test, const programAnswer& answer, const std::string& name) {
		if(answer.exit != 0) return "refused with exit " + std::to_string(answer.exit) + ": " + answer.all();
		return test.read(name);
	}
}

std::string editChecks::batchOf(const sections& commands) {
	std::string batch;
	for(const auto& [command, text] : commands) batch += BOUNDARY + " " + command + "\n" + text + "\n";
	return batch + BOUNDARY + "\n";
}

programAnswer editChecks::runBatch(testCase& test, const std::string& content, const sections& commands) {
	test.write("batched.txt", content);
	return test.ft({"batch", "batched.txt"}, {.input = batchOf(commands)});
}

std::string editChecks::batched(testCase& test, const std::string& content, const sections& commands) {
	return contentOrRefusal(test, runBatch(test, content, commands), "batched.txt");
}

programAnswer editChecks::runReplace(testCase& test, const std::string& content, const Strings& arguments) {
	test.write("replaced.txt", content);
	Strings command = arguments;
	command.push_back("replaced.txt");
	return test.ft(command);
}

std::string editChecks::replaced(testCase& test, const std::string& content, const Strings& arguments) {
	return contentOrRefusal(test, runReplace(test, content, arguments), "replaced.txt");
}

std::string editChecks::numberedLines(int first, int last) {
	std::string lines;
	for(int number = first; number <= last; number++) lines += std::to_string(number) + "\n";
	return lines;
}

std::string editChecks::modeOf(const testCase& test, const std::string& name) {
	const std::optional<struct stat> status = files::status(test.pathOf(name));
	if(!status) return "none: " + files::lastProblem();
	return text::format("%o", status->st_mode & 07777);
}

void editChecks::makeHardLink(testCase& test, const std::string& from, const std::string& to) {
	if(::link(test.pathOf(from).c_str(), test.pathOf(to).c_str()) != 0) test.stop("cannot link " + to + " to " + from);
}

testArchives::tarMember editChecks::file(const std::string& name, const std::string& content, mode_t mode) {
	return {.name = name, .content = content, .mode = mode};
}

testArchives::tarMember editChecks::folder(const std::string& name, mode_t mode) {
	return {.name = name, .kind = '5', .mode = mode};
}

testArchives::tarMember editChecks::softLink(const std::string& name, const std::string& target) {
	return {.name = name, .kind = '2', .linkTarget = target, .mode = 0755};
}

testArchives::tarMember editChecks::hardLink(const std::string& name, const std::string& target, mode_t mode) {
	return {.name = name, .kind = '1', .linkTarget = target, .mode = mode};
}

void editChecks::writeTar(testCase& test, const std::string& name,
	const std::vector<testArchives::tarMember>& members) {
	std::string tar;
	for(const testArchives::tarMember& member : members) tar += testArchives::tarBlocks(member);
	test.write(name, tar + testArchives::tarEnd());
}

programAnswer editChecks::extract(testCase& test, const std::string& archive, const std::string& to) {
	return test.ft({"archive", "--to", to, "extract", archive});
}

std::string editChecks::saved(testCase& test, const Strings& paths) {
	Strings command = {"--records", "snapshot", "save"};
	command.insert(command.end(), paths.begin(), paths.end());
	const programAnswer answer = test.ft(command);
	const std::optional<regex::match> id = regex::first("~\\d{8}-\\d{6}-[0-9a-f]{4}~", answer.all());
	if(!id) test.stop("no snapshot saved: " + answer.all());
	return (*id)[0];
}

programAnswer editChecks::restore(testCase& test, const std::string& id) {
	return test.ft({"snapshot", "--id", id, "restore"});
}

startedProgram editChecks::waitingForMore(const Strings& arguments, const std::string& input) {
	Strings command = arguments;
	command.insert(command.begin(), builtPrograms::path("ft"));
	startedProgram started(command, {.isSpokenTo = true});
	started.send(input);
	const std::string status = "/proc/" + started.pidText() + "/stat";
	waitFor([&status]() { return text::contains(files::read(status).value_or(""), "(ft) S "); });
	return started;
}
