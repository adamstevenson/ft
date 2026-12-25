// A log that cannot be read to its end is refused with the reason, and one that reports no size is read all the same.
#include "process.h"
#include "testCase.h"
#include "testEnvironment.h"

namespace {
	// A read of bad.log that starts at one of the offsets from FAIL_FROM up to FAIL_TO fails, as on a damaged disk.
	const std::string SHIM = R"(#define _GNU_SOURCE
#include <dlfcn.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static int fails(int descriptor, off_t offset) {
	char link[64];
	char path[4096];
	const char* from = getenv("FAIL_FROM");
	const char* to = getenv("FAIL_TO");
	if(from == NULL || to == NULL) return 0;
	snprintf(link, sizeof(link), "/proc/self/fd/%d", descriptor);
	const ssize_t length = readlink(link, path, sizeof(path) - 1);
	if(length < 8 || strncmp(path + length - 8, "/bad.log", 8) != 0) return 0;
	return offset >= atoll(from) && offset < atoll(to);
}

ssize_t read(int descriptor, void* into, size_t size) {
	ssize_t (*own)(int, void*, size_t) = dlsym(RTLD_NEXT, "read");
	if(!fails(descriptor, lseek(descriptor, 0, SEEK_CUR))) return own(descriptor, into, size);
	errno = EIO;
	return -1;
}
)";

	// The environment in which those reads fail; nothing where no compiler is.
	std::optional<Strings> failing(testCase& test, const std::string& from, const std::string& to) {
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
		return testEnvironment::with({{"LD_PRELOAD", library}, {"FAIL_FROM", from}, {"FAIL_TO", to}});
	}

	std::string linesFrom(int first, int last) {
		std::string lines;
		for(int number = first; number <= last; number++) lines += text::format("line %06d of the log\n", number);
		return lines;
	}

	const std::string REASON = "cannot read bad.log: Input/output error";

	void unreadable(testCase& test) {
		const std::optional<Strings> environment = failing(test, "0", "1000000");
		if(!environment) return;
		test.write("bad.log", linesFrom(1, 4));
		test.answers("a log that cannot be read is not an empty one",
			test.ft({"tail", "bad.log"}, {.environment = environment}), 1, REASON);
		test.answers("and leaves no cursor behind", test.ft({"tail", "bad.log"}), 0, "first read, the last 4 lines");
		test.answers("nor is it one that was cut", test.ft({"tail", "bad.log"}, {.environment = environment}), 1,
			REASON);
		test.answers("and the cursor stays where it was", test.ft({"tail", "bad.log"}), 2, "no new lines");
	}

	void damagedInTheMiddle(testCase& test) {
		const std::optional<Strings> environment = failing(test, "100000", "200000");
		if(!environment) return;
		test.write("bad.log", linesFrom(1, 10));
		test.ft({"tail", "bad.log"});
		test.append("bad.log", linesFrom(11, 12000));
		test.answers("the lines after a place that cannot be read do not pass for all",
			test.ft({"tail", "bad.log"}, {.environment = environment}), 1, REASON);
		test.answers("and all of them are new to the next read", test.ft({"tail", "bad.log"}), 0,
			"11990 new lines");
	}

	void withoutASize(testCase& test) {
#ifdef __linux__
		const programAnswer status = test.ft({"tail", "--pattern", "^Name:", "/proc/self/status"});
		test.answers("a file of /proc is read though it reports no size", status, 0,
			"the last 1 line matching pattern");
		test.check("and its line is shown", status.says("\nName:\tft\n"), status.all());
#endif
		test.write("empty.log", "");
		test.answers("an empty log has no lines", test.ft({"tail", "empty.log"}), 2, "the last 0 lines (of 0 bytes)");
	}

	const testGroup GROUP("data", {{"tail of a log that cannot be read", unreadable},
		{"tail of a log damaged in the middle", damagedInTheMiddle}, {"tail of a file without a size", withoutASize}});
}
