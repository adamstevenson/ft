#include "toySources.h"

#include "files.h"
#include "process.h"
#include "testEnvironment.h"

#include <algorithm>

namespace {
	// NAME stands for the program's own.
	const std::string PROGRAM = R"TEXT(#include "programVersion.h"

#include <cstdio>
#include <cstdlib>
#include <string>

int main(int count, char** values) {
	std::string call = "NAME";
	for(int index = 1; index < count; index++) call += std::string(" ") + values[index];
	if(call == "ft --version") std::puts(programVersion::text().c_str());
	std::FILE* log = std::fopen(std::getenv("TOY_LOG"), "a");
	std::fprintf(log, "%s\n", call.c_str());
	std::fclose(log);
	const char* broken = std::getenv("TOY_BROKEN");
	if(broken == nullptr || std::string(broken) != "NAME") return 0;
	std::fputs("NAME is broken\n", stderr);
	return 1;
}
)TEXT";

	const std::string CLAUDE = R"TEXT(#!/bin/sh
echo "claude $*" >> "$TOY_LOG"
registration=$HOME/registration
case "$1 $2" in
	"mcp get")
		[ -f "$registration" ] || exit 1
		printf 'ftmcp:\n  Scope: User config (available in all your projects)\n  Command: %s\n' "$(cat "$registration")"
		;;
	"mcp add")
		shift $(($# - 1))
		echo "$1" > "$registration"
		;;
	"mcp remove") rm "$registration" ;;
esac
)TEXT";
}

toySources::toySources(testCase& test)
	: test(test), sources(test.pathOf("sources")), homeFolder(test.pathOf("home")) {
	test.makeFolder("home");
	test.write("programs/claude", CLAUDE, 0755);
	copyScripts();
	writePrograms();
	setEnvironment();
}

std::string toySources::original() {
	return files::folderOf(files::folderOf(process::ownPath()));
}

void toySources::copyScripts() {
	for(const std::string name : {"Makefile", "VERSION", "install.sh", "uninstall.sh", "scripts/checkRelease.sh",
		"scripts/partChoice.sh", "src/support/programVersion.h", "src/support/programVersion.cpp"}) {
		const std::optional<std::string> content = files::read(original() + "/" + name);
		if(!content) test.stop("cannot read " + name + " of the sources: " + files::lastProblem());
		mode_t mode = 0644;
		if(text::endsWith(name, ".sh")) mode = 0755;
		test.write("sources/" + name, *content, mode);
	}
}

void toySources::writePrograms() {
	for(const std::string name : {"ft", "ft-mcp", "ft-hook", "leanft", "codeloop"}) {
		test.write("sources/src/programs/" + name + ".cpp", text::replace("NAME", name, PROGRAM));
	}
	test.write("sources/src/programs/withoutLibraries.cpp", "");
	test.write("sources/thirdParty/yyjson/yyjson.c", "int yyjson = 0;\n");
}

void toySources::setEnvironment() const {
	for(const std::string name : {"MAKEFLAGS", "MFLAGS", "MAKELEVEL", "PREFIX", "PARTS", "CLAUDE_CONFIG_DIR", "FT_CONFIG",
		"XDG_CONFIG_HOME", "XDG_STATE_HOME", "DESTDIR", "TOY_BROKEN"}) {
		testEnvironment::unset(name);
	}
	testEnvironment::set("HOME", homeFolder);
	testEnvironment::set("PATH", test.pathOf("programs") + ":" + process::environmentValue("PATH"));
	testEnvironment::set("TOY_LOG", test.pathOf("calls"));
	testEnvironment::set("JOBS", "2");
	testEnvironment::set("OPTIMIZE", "-O0");
	testEnvironment::set("SMALLER", "");
	testEnvironment::set("SHRUNK", "");
}

programAnswer toySources::run(const std::string& script, const Strings& options) const {
	Strings command = {"/bin/sh", sources + "/" + script};
	command.insert(command.end(), options.begin(), options.end());
	return programAnswer::of(command);
}

programAnswer toySources::make(const Strings& arguments) const {
	Strings command = {"make", "-C", sources};
	command.insert(command.end(), arguments.begin(), arguments.end());
	return programAnswer::of(command);
}

void toySources::putRealSwitches(const std::string& folder) const {
	for(const std::string name : {"ft-hook", "leanft"}) {
		const std::string target = folder + "/" + name;
		files::removeFile(target);
		const bool isCopied = files::copy(original() + "/build/" + name, target) && files::setMode(target, 0755);
		if(!isCopied) test.stop("cannot copy " + name + ": " + files::lastProblem());
	}
}

std::string toySources::namesIn(const std::string& folder) {
	return text::trim(text::replace("\n", " ", programAnswer::of({"ls", "-A", folder}).output));
}

std::string toySources::calls() const {
	const std::string made = test.read("calls");
	test.write("calls", "");
	return made;
}

void toySources::breakProgram(const std::string& name) {
	testEnvironment::set("TOY_BROKEN", name);
}

void toySources::registerServer(const std::string& program) const {
	test.write(homeFolder + "/registration", program + "\n");
}

std::string toySources::registered() const {
	return text::trim(test.read(homeFolder + "/registration"));
}
