#include "testCase.h"

#include "files.h"
#include "testEnvironment.h"

#include <sys/stat.h>
#include <unistd.h>

namespace {
	constexpr long long EXCERPT_BYTES = 800;

	std::vector<testGroup::member>& members() {
		static std::vector<testGroup::member> all;
		return all;
	}

	std::string excerptOf(const Json& value) {
		Json::Style style = Json::PLAIN;
		style.replacesInvalid = true;
		return text::part(value.encoded(style).value_or(""), 0, EXCERPT_BYTES);
	}

	void addResult(const std::string& path, const Json& result) {
		Json::Style style = Json::PLAIN;
		style.replacesInvalid = true;
		files::append(path, result.encoded(style).value_or("{}") + "\n");
	}
}

testCase::testCase(const std::string& root, const std::string& resultsPath)
	: root(root), resultsPath(resultsPath), ownFolder(root + "/files") {
	require(files::makeFolder(ownFolder, 0755), "make " + ownFolder);
	require(files::makeFolder(root + "/tmp", 0700), "make " + root + "/tmp");
	testEnvironment::set("TMPDIR", root + "/tmp");
	testEnvironment::set("XDG_STATE_HOME", root + "/state");
	testEnvironment::set("XDG_CONFIG_HOME", root + "/config");
	testEnvironment::unset("FT_CONFIG");
	require(::chdir(ownFolder.c_str()) == 0, "enter " + ownFolder);
}

void testCase::check(const std::string& label, bool holds, const std::string& detail) {
	if(holds) {
		passed++;
		return;
	}
	addResult(resultsPath, Json::object({{"failed", label}, {"detail", text::part(detail, 0, EXCERPT_BYTES)}}));
}

void testCase::same(const std::string& label, const Json& answer, const Json& expected) {
	const bool holds = answer == expected;
	std::string detail;
	if(!holds) detail = "expected: " + excerptOf(expected) + "\nanswered: " + excerptOf(answer);
	check(label, holds, detail);
}

void testCase::answers(const std::string& label, const programAnswer& answer, int exit, std::string_view words) {
	const bool holds = answer.exit == exit && text::contains(answer.all(), words);
	std::string detail;
	if(!holds) {
		detail = "expected: exit " + std::to_string(exit) + " and " + excerptOf(std::string(words))
			+ "\nanswered: exit " + std::to_string(answer.exit) + " and " + excerptOf(answer.all());
	}
	check(label, holds, detail);
}

void testCase::inTime(const std::string& label, const programAnswer& answer, double seconds) {
	check(label, answer.processorSeconds < seconds, text::format("%.2f seconds", answer.processorSeconds));
}

void testCase::stop(const std::string& reason) {
	check("the test ran to its end", false, reason);
	reportPassed();
	::_exit(1);
}

void testCase::reportPassed() const {
	addResult(resultsPath, Json::object({{"passed", passed}}));
}

void testCase::require(bool isDone, const std::string& doing) {
	if(!isDone) stop("cannot " + doing + ": " + files::lastProblem());
}

std::string testCase::newFolder() {
	foldersMade++;
	const std::string path = root + "/folder" + std::to_string(foldersMade);
	require(files::makeFolder(path, 0755), "make " + path);
	return path;
}

std::string testCase::pathOf(const std::string& name) const {
	if(text::startsWith(name, "/")) return name;
	return ownFolder + "/" + name;
}

void testCase::write(const std::string& name, std::string_view content, mode_t mode) {
	const std::string path = pathOf(name);
	const std::string above = files::folderOf(path);
	if(!files::isFolder(above)) require(files::makeFolder(above, 0755, true), "make " + above);
	require(files::write(path, content), "write " + path);
	if(mode != 0) require(files::setMode(path, mode), "set the mode of " + path);
}

void testCase::append(const std::string& name, std::string_view content) {
	require(files::append(pathOf(name), content), "append to " + name);
}

void testCase::makeFolder(const std::string& name, mode_t mode) {
	const std::string path = pathOf(name);
	if(!files::isFolder(path)) require(files::makeFolder(path, 0755, true), "make " + path);
	require(files::setMode(path, mode), "set the mode of " + path);
}

void testCase::makeLink(const std::string& target, const std::string& name) {
	require(files::makeLink(target, pathOf(name)), "link " + name);
}

void testCase::makePipe(const std::string& name, mode_t mode) {
	const bool isMade = ::mkfifo(pathOf(name).c_str(), mode) == 0;
	if(!isMade) files::setSystemProblem();
	require(isMade, "make the pipe " + name);
}

void testCase::setTime(const std::string& name, long long epoch) {
	require(files::setTimes(pathOf(name), epoch), "date " + name);
}

std::string testCase::read(const std::string& name) const {
	return files::read(pathOf(name)).value_or("");
}

programAnswer testCase::ft(const Strings& arguments, const programOptions& options) const {
	Strings command = arguments;
	command.insert(command.begin(), builtPrograms::path("ft"));
	return programAnswer::of(command, options);
}

testGroup::testGroup(const std::string& suite, const std::vector<listedTest>& tests) {
	for(const listedTest& test : tests) members().push_back({suite, test});
}

const std::vector<testGroup::member>& testGroup::all() {
	return members();
}
