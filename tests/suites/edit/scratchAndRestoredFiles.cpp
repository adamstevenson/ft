// Scratch paths of a job folder spelled in two ways, what a restore put away, and files that go while they are saved.
#include "caseMisses.h"
#include "editChecks.h"
#include "fail.h"
#include "files.h"
#include "snapshotStore.h"
#include "testEnvironment.h"

using namespace editChecks;

namespace {
	std::string scratchFile(testCase& test) {
		const std::string answer = test.ft({"tmp"}).output;
		return text::trim(answer.substr(std::min(answer.find('/'), answer.size())));
	}

	void otherSpellings(testCase& test) {
		test.makeFolder("job");
		test.makeLink("job", "short");
		for(const std::string& spelling : Strings{"job/.", "short"}) {
			testEnvironment::set("CLAUDE_JOB_DIR", test.pathOf("job"));
			const std::string made = scratchFile(test);
			testEnvironment::set("CLAUDE_JOB_DIR", test.folder() + "/" + spelling);
			test.answers("tmp list knows the file by " + spelling, test.ft({"tmp", "list"}), 0, made);
			test.answers("and clean removes it", test.ft({"tmp", "clean"}), 0, "removed 1 scratch path");
			test.check("so it is gone", !files::exists(made));
		}
	}

	void pathsOfAnotherFolder(testCase& test) {
		testEnvironment::set("CLAUDE_JOB_DIR", test.pathOf("job"));
		test.write("elsewhere/kept", "x");
		test.write("job/tmp/.ft-tmp-manifest.json", "[\"" + test.pathOf("elsewhere/kept") + "\"]");
		test.ft({"tmp", "clean"});
		test.check("clean leaves a file of another folder", files::exists("elsewhere/kept"));
		test.check("and its entry", text::contains(test.read("job/tmp/.ft-tmp-manifest.json"), "elsewhere/kept"),
			test.read("job/tmp/.ft-tmp-manifest.json"));
	}

	void putAway(testCase& test) {
		test.write("p/link", "v1\n");
		test.write("p/pipe", "v1\n");
		test.write("p/gone", "v1\n");
		const std::string id = saved(test, {"p"});
		for(const std::string& name : Strings{"p/link", "p/pipe", "p/gone"}) files::removeFile(name);
		test.makeLink("/etc/hostname", "p/link");
		test.makePipe("p/pipe");
		const programAnswer answer = restore(test, id);
		test.answers("restore says it replaced a symlink and where that led", answer, 0,
			"p/link (it had become a symlink to /etc/hostname, now replaced)");
		test.answers("or a pipe", answer, 0, "p/pipe (it had become a named pipe, now replaced)");
		test.answers("and what had been deleted", answer, 0, "p/gone (it had been deleted)");
	}

	void goneWhileSaved(testCase& test) {
		test.write("src/kept", "x");
		test.write("src/brief", "x");
		test.write("named", "x");
		caseMisses misses;
		const auto walked = snapshotStore::pathsNamedBy({"src"}, misses);
		const auto named = snapshotStore::pathsNamedBy({"src", "named"}, misses);
		files::removeFile("src/brief");
		const snapshotStore::saving outcome = snapshotStore::save(walked, "");
		test.check("a file met in a walk that goes before it is copied ends no save",
			outcome.snapshot.files.size() == 1);
		test.same("and is told of", outcome.vanished, Strings{test.pathOf("src/brief")});
		files::removeFile("named");
		const auto refused = failureOf([&]() { snapshotStore::save(named, ""); });
		test.check("one the call named does", refused && text::contains(refused->message, "named"));
		files::removeFile("src/kept");
		test.check("as does a folder with nothing left",
			failureOf([&]() { snapshotStore::save(walked, ""); }).has_value());
	}

	const testGroup GROUP("edit", {{"a job folder in two spellings", otherSpellings},
		{"scratch paths of another folder", pathsOfAnotherFolder}, {"what a restore replaced", putAway},
		{"files that go while they are saved", goneWhileSaved}});
}
