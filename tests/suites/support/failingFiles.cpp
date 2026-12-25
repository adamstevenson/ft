// Files and folders that cannot be read or written to their end: nothing passes for whole, and the reason is right.
#include "fail.h"
#include "fileStretch.h"
#include "files.h"
#include "process.h"
#include "testCase.h"
#include "testEnvironment.h"

#include <sys/resource.h>

namespace {
	// Stands before the C library's own functions in a program that loads it, and has the one FAILING names fail.
	const std::string SHIM = R"(#define _GNU_SOURCE
#include <dirent.h>
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

static int fails(const char* function) {
	const char* failing = getenv("FAILING");
	return failing != NULL && strcmp(failing, function) == 0;
}

struct dirent* readdir(DIR* folder) {
	static int given = 0;
	struct dirent* (*own)(DIR*) = dlsym(RTLD_NEXT, "readdir");
	if(!fails("readdir") || given++ < 5) return own(folder);
	errno = EIO;
	return NULL;
}

int close(int descriptor) {
	int (*own)(int) = dlsym(RTLD_NEXT, "close");
	struct stat status;
	const int isWritten = (fcntl(descriptor, F_GETFL) & O_ACCMODE) != O_RDONLY && fstat(descriptor, &status) == 0
		&& S_ISREG(status.st_mode);
	const int answer = own(descriptor);
	if(!fails("close") || !isWritten) return answer;
	errno = ENOSPC;
	return -1;
}
)";

	// The environment in which a function of the C library fails; nothing where no compiler is.
	std::optional<Strings> failing(testCase& test, const std::string& function) {
#ifndef __linux__
		return std::nullopt;
#endif
		if(process::find("cc").empty()) return std::nullopt;
		const std::string folder = test.newFolder();
		const std::string library = folder + "/shim.so";
		test.write(folder + "/shim.c", SHIM);
		const programAnswer made =
			programAnswer::of({"cc", "-shared", "-fPIC", "-o", library, folder + "/shim.c", "-ldl"});
		if(made.exit != 0) test.stop(made.errors);
		return testEnvironment::with({{"LD_PRELOAD", library}, {"FAILING", function}});
	}

	void folderReadInPart(testCase& test) {
		const std::optional<Strings> environment = failing(test, "readdir");
		if(!environment) return;
		for(const char* name : {"a", "b", "c", "d", "e", "f"}) test.write(std::string("source/") + name, "text\n");
		const std::vector<Strings> commands = {{"cp", "source", "copied"}, {"ls", "source"}, {"hash", "source"}};
		for(const Strings& command : commands) {
			const programAnswer answer = test.ft(command, {.environment = environment});
			test.check("ft " + command[0] + " of a folder it can read in part does not pass that off as all",
				answer.exit != FT_OK, answer.all());
		}
		test.answers("ls names the folder", test.ft({"ls", "source"}, {.environment = environment}), 2,
			"could not read source/");
	}

	void writesThatFailAtTheEnd(testCase& test) {
		const std::optional<Strings> environment = failing(test, "close");
		if(!environment) return;
		const std::string reason = "No space left on device";
		test.answers("a new file that cannot be closed names the reason",
			test.ft({"write", "new.txt"}, {.input = "text\n", .environment = environment}), FT_ERROR, reason);
		test.write("old.txt", "one\n");
		test.answers("so does a file that is written anew",
			test.ft({"replace", "one", "1", "old.txt"}, {.environment = environment}), FT_ERROR, reason);
		test.same("which stays as it was", test.read("old.txt"), "one\n");
	}

	void copyOfAFolder(testCase& test) {
		files::setProblem("an earlier reason");
		test.check("a folder cannot be copied as a file", !files::copy(test.folder(), test.pathOf("copy.txt")));
		test.same("for this reason", files::lastProblem(), "Is a directory");
	}

	std::string reasonOfStretches(const std::string& path, long long size) {
		const std::optional<ftError> failure = failureOf([&] {
			fileStretch::each(path, size, [](std::size_t, const std::string&) {}, [](std::size_t) {});
		});
		if(!failure) return "";
		return failure->message;
	}

	void stretchesOfAFile(testCase& test) {
		const std::string content = text::repeat("a line of text\n", 100000);
		test.write("large.txt", content);
		const std::string path = test.pathOf("large.txt");
		const long long size = static_cast<long long>(content.size());
		test.same("a whole file is read", reasonOfStretches(path, size), "");
		test.same("one that lost bytes changed", reasonOfStretches(path, size + 1),
			"cannot read " + path + ": it changed while it was read");
		struct rlimit before = {};
		::getrlimit(RLIMIT_NOFILE, &before);
		const struct rlimit none = {0, before.rlim_max};
		::setrlimit(RLIMIT_NOFILE, &none);
		const std::string reason = reasonOfStretches(path, size);
		::setrlimit(RLIMIT_NOFILE, &before);
		test.same("one that cannot be opened did not", reason, "cannot read " + path + ": Too many open files");
	}

	const testGroup GROUP("support", {{"a folder read in part", folderReadInPart},
		{"writes that fail at the end", writesThatFailAtTheEnd}, {"a copy of a folder", copyOfAFolder},
		{"stretches of a file", stretchesOfAFile}});
}
