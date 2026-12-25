// Edits of one file by several programs at once: none is lost without a word.
#include "editChecks.h"
#include "files.h"
#include "openDescriptor.h"
#include "testEnvironment.h"
#include "wallClock.h"

#include <deque>
#include <fcntl.h>
#include <sys/file.h>

namespace {
	using namespace editChecks;

	constexpr int ROUNDS = 10;
	constexpr double UNTIL_IT_WAITS = 0.3;

	startedProgram startedBatch(const std::string& path, const std::string& anchor, const std::string& with) {
		startedProgram batch({builtPrograms::path("ft"), "batch", path}, {.isSpokenTo = true});
		batch.send(batchOf({{"replace", anchor}, {"with", with}}));
		batch.closeInput();
		return batch;
	}

	void twoBatches(testCase& test) {
		std::string lost;
		for(int round = 0; round < ROUNDS; round++) {
			test.write("shared.txt", "first = 1\nsecond = 2\n");
			startedProgram one = startedBatch("shared.txt", "first = 1", "first = 100");
			startedProgram other = startedBatch("shared.txt", "second = 2", "second = 200");
			const bool areDone = one.ending().exit == 0 && other.ending().exit == 0;
			const std::string content = test.read("shared.txt");
			if(!areDone || content != "first = 100\nsecond = 200\n") lost = content;
		}
		test.check("two batches at once both take effect", lost.empty(), lost);
	}

	// Locked as an edit of ft locks it.
	int lockedByAnEdit(testCase& test, const std::string& name) {
		const int descriptor = ::open(test.pathOf(name).c_str(), O_RDWR | O_CLOEXEC);
		struct flock wholeFile {};
		wholeFile.l_type = F_WRLCK;
		wholeFile.l_whence = SEEK_SET;
		if(::fcntl(descriptor, F_OFD_SETLK, &wholeFile) != 0) test.stop("cannot lock " + name);
		return descriptor;
	}

	// The test holds the file as another edit does, and puts a new one in its place meanwhile.
	void waitingForAnEdit(testCase& test, const std::string& label, const Strings& command, const std::string& input) {
		test.write("held.txt", "one\ntwo\n");
		openDescriptor held(lockedByAnEdit(test, "held.txt"));
		Strings line = command;
		line.insert(line.begin(), builtPrograms::path("ft"));
		startedProgram edit(line, {.isSpokenTo = true});
		edit.send(input);
		edit.closeInput();
		waitFor([&edit]() { return !edit.isRunning(); }, UNTIL_IT_WAITS);
		test.write("next.txt", "one\nchanged\n");
		if(!files::rename("next.txt", "held.txt")) test.stop("cannot replace held.txt: " + files::lastProblem());
		held.close();
		const int exit = edit.ending().exit;
		test.check(label, exit == 0 && test.read("held.txt") == "ONE\nchanged\n",
			"exit " + std::to_string(exit) + ": " + test.read("held.txt"));
	}

	void editsThatWait(testCase& test) {
		waitingForAnEdit(test, "a batch waits for another edit and works on its result", {"batch", "held.txt"},
			batchOf({{"replace", "one"}, {"with", "ONE"}}));
		waitingForAnEdit(test, "so does setlines", {"setlines", "held.txt", "1", "1"}, "ONE\n");
	}

	void lockThatStays(testCase& test) {
		const std::string batch = batchOf({{"replace", "one"}, {"with", "ONE"}});
		test.write("held.txt", "one\n");
		const openDescriptor held(lockedByAnEdit(test, "held.txt"));
		const programAnswer edit = test.ft({"batch", "held.txt"}, {.input = batch});
		test.check("a lock that another program keeps stops no edit",
			edit.exit == 0 && test.read("held.txt") == "ONE\n", edit.all());
		test.write("flocked.txt", "one\n");
		const openDescriptor flocked(::open(test.pathOf("flocked.txt").c_str(), O_RDONLY | O_CLOEXEC));
		if(::flock(flocked.get(), LOCK_EX) != 0) test.stop("cannot lock flocked.txt");
		const programAnswer beside = test.ft({"batch", "flocked.txt"}, {.input = batch});
		test.check("nor does one of flock", beside.exit == 0 && test.read("flocked.txt") == "ONE\n", beside.all());
	}

	void locksOfManyFiles(testCase& test) {
		const Strings names = {"a.txt", "b.txt", "c.txt"};
		std::deque<openDescriptor> locks;
		for(const std::string& name : names) {
			test.write(name, "one\n");
			locks.emplace_back(lockedByAnEdit(test, name));
		}
		const std::string batch = batchOf({{"replace", "one"}, {"with", "ONE"}});
		double start = wallClock::preciseNow();
		const programAnswer dry = test.ft({"batch", "--dry", "a.txt", "b.txt", "c.txt"}, {.input = batch});
		test.check("a dry run waits for no lock", dry.exit == 0 && wallClock::preciseNow() - start < 3, dry.all());
		start = wallClock::preciseNow();
		const programAnswer edit = test.ft({"batch", "a.txt", "b.txt", "c.txt"}, {.input = batch});
		test.check("a batch waits for the locks of all its files no longer than for one", edit.exit == 0
			&& wallClock::preciseNow() - start < 9 && test.read("c.txt") == "ONE\n", edit.all());
	}

	// What checks the syntax runs between the read and the write, so one that changes the file stands for an editor
	// that saves it then.
	void savedMeanwhile(testCase& test) {
		const std::string source = "<?php\n$a = 1;\n";
		const std::string saved = source + "// saved by an editor\n";
		test.write("saved.php", saved);
		test.write("programs/php", "#!/bin/sh\ncat saved.php > edited.php\n", 0755);
		const std::optional<Strings> environment = testEnvironment::with(
			{{"PATH", test.pathOf("programs") + ":" + process::environmentValue("PATH")}});
		test.write("edited.php", source);
		const programAnswer batch = test.ft({"batch", "edited.php"},
			{.input = batchOf({{"replace", "1"}, {"with", "2"}}), .environment = environment});
		test.answers("a batch refuses a file that changed after it was read", batch, 1, "changed by another program");
		test.same("and keeps what was written to it", test.read("edited.php"), saved);
		test.write("edited.php", source);
		const programAnswer lines = test.ft({"setlines", "edited.php", "2", "2"},
			{.input = "$a = 2;\n", .environment = environment});
		test.answers("setlines does too", lines, 1, "changed by another program");
		test.same("and keeps it as well", test.read("edited.php"), saved);
	}

	const testGroup GROUP("edit", {{"two batches of one file at once", twoBatches},
		{"an edit waits for another", editsThatWait}, {"a lock that stays", lockThatStays},
		{"locks of many files", locksOfManyFiles},
		{"a file saved during its edit", savedMeanwhile}});
}
