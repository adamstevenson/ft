// Files that another program writes while ft is about to: no version is mixed with another, and none is lost unsaid.
#include "fail.h"
#include "fileVersion.h"
#include "files.h"
#include "programAnswer.h"
#include "startedProgram.h"
#include "streamWriter.h"
#include "testCase.h"

#include <sys/file.h>
#include <fcntl.h>
#include <unistd.h>

namespace {
	constexpr int ROUNDS = 25;
	const std::string CHANGED = "changed by another program";

	Strings ftCommand(Strings arguments) {
		arguments.insert(arguments.begin(), builtPrograms::path("ft"));
		return arguments;
	}

	bool refusal(const std::optional<ftError>& error) {
		return error && text::contains(error->message, CHANGED);
	}

	void replacesAtOnce(testCase& test) {
		std::string numbers;
		for(int number = 1000000; number < 1008000; number++) numbers += std::to_string(number) + "\n";
		for(int round = 0; round < ROUNDS; round++) {
			test.write("big.txt", "title: a long first line of the file\n" + numbers + "the end\n");
			startedProgram last(ftCommand({"rereplace", "^the (end)$", "THE $1", "big.txt"}));
			startedProgram first(ftCommand({"replace", "a long first line of the file", "short", "big.txt"}));
			std::string title = "title: a long first line of the file\n";
			std::string end = "the end\n";
			if(first.ending().exit == 0) title = "title: short\n";
			if(last.ending().exit == 0) end = "THE end\n";
			const bool isWhole = test.read("big.txt") == title + numbers + end;
			test.check("two replaces at once leave the file with the edits that report success, and nothing else", isWhole);
			if(!isWhole) return;
		}
	}

	void writesAtOnce(testCase& test) {
		for(int round = 0; round < ROUNDS; round++) {
			const std::string name = "new" + std::to_string(round) + ".txt";
			startedProgram one(ftCommand({"write", name}), {.isSpokenTo = true});
			startedProgram two(ftCommand({"write", name}), {.isSpokenTo = true});
			one.send("one\n");
			two.send("two\n");
			one.closeInput();
			two.closeInput();
			const bool isOneMade = one.ending().exit == 0;
			const bool isTwoMade = two.ending().exit == 0;
			test.check("of two writes that make one file only one reports success", isOneMade != isTwoMade);
			std::string made = "two\n";
			if(isOneMade) made = "one\n";
			test.same("and the file is the one it wrote", test.read(name), made);
			if(isOneMade == isTwoMade) return;
		}
		test.same("no temporary file is left", files::names(test.folder()).value_or(Strings{}).size(), ROUNDS);
	}

	void changedBeforeTheReplacement(testCase& test) {
		test.write("edited.txt", "one\ntwo\n");
		streamWriter replaced("edited.txt", "\n");
		replaced.writeRaw("mine\n");
		test.write("edited.txt", "ONE\ntwo\n");
		test.check("an edit is refused when another file took the place", refusal(failureOf([&]() { replaced.commit(); })));
		test.same("which stays", test.read("edited.txt"), "ONE\ntwo\n");

		streamWriter appended("edited.txt", "\n");
		appended.writeRaw("mine\n");
		files::append("edited.txt", "three\n");
		test.check("and when the file was written in place", refusal(failureOf([&]() { appended.commit(); })));

		streamWriter kept("edited.txt", "\n");
		files::append("edited.txt", "four\n");
		test.check("its start is not kept either", refusal(failureOf([&]() { kept.keepStart(4); })));

		const fileVersion read = fileVersion::of("edited.txt");
		files::append("edited.txt", "five\n");
		test.check("a rewrite is refused by the version its caller read",
			refusal(failureOf([&]() { streamWriter::rewrite("edited.txt", "mine\n", read); })));
		streamWriter::rewrite("edited.txt", "mine\n");
		test.same("a file nobody touched is replaced", test.read("edited.txt"), "mine\n");
	}

	// Such as a daemon that locks its own settings for as long as it runs.
	void lockedByAnother(testCase& test) {
		test.write("locked.txt", "one\n");
		const int descriptor = ::open("locked.txt", O_RDONLY | O_CLOEXEC);
		if(descriptor < 0 || ::flock(descriptor, LOCK_EX) != 0) test.stop("cannot lock locked.txt");
		test.answers("a lock of another program keeps no edit waiting for good",
			test.ft({"replace", "one", "two", "locked.txt"}, {.timeout = 20}), 0, "1 replacement");
		::close(descriptor);
	}
}

const testGroup GROUP("edit", {{"replaces at once", replacesAtOnce}, {"writes at once", writesAtOnce},
	{"changed before the replacement", changedBeforeTheReplacement}, {"locked by another program", lockedByAnother}});
