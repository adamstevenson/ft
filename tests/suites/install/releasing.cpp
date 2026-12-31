// The version, make dist and make check-release.
#include "files.h"
#include "toySources.h"

namespace {
	// The toy sources as the last commit of a repository.
	void commitAll(testCase& test, const toySources& sources) {
		const programAnswer made = programAnswer::ofShell("cd '" + sources.folder() + "' && git init -q && git add . "
			"&& git -c user.name=tester -c user.email=t@example.com commit -qm x");
		if(made.exit != 0) test.stop("no repository: " + made.all());
	}

	void oneVersion(testCase& test) {
		const std::string version = text::trim(files::read(toySources::original() + "/VERSION").value_or(""));
		test.same("ft --version is the content of the file VERSION", test.ft({"--version"}).output, "ft " + version + "\n");
		const programAnswer server = programAnswer::of({builtPrograms::path("ft-mcp")},
			{.input = R"({"jsonrpc":"2.0","id":1,"method":"initialize","params":{}})" "\n"});
		test.same("and so is what the server says of itself", server.json()["result"]["serverInfo"]["version"], version);
	}

	void archive(testCase& test) {
		const toySources sources(test);
		test.write("sources/.gitignore", "build/\n.private-words\n");
		commitAll(test, sources);
		const programAnswer made = sources.make({"dist"});
		test.same("make dist ends well", made.exit, 0);
		const programAnswer names = programAnswer::of({"tar", "-tzf", sources.folder() + "/build/ft-1.0.1.tar.gz"});
		test.check("the archive has the sources in a folder of their own, and no history",
			names.says("ft-1.0.1/Makefile\n") && names.says("ft-1.0.1/src/programs/ft.cpp\n") && !names.says(".git/")
				&& !names.says("build"), names.all());

		test.write("sources/.private-words", "yyjson\n");
		test.answers("private words stop it where there is a list", sources.make({"dist"}), 2, "hold a word of");
		files::removeFile("sources/.private-words");
		test.append("sources/VERSION", "\n");
		test.answers("a change that is not committed stops it", sources.make({"dist"}), 2, " M VERSION");
		test.same("without the history", programAnswer::of({"rm", "-r", sources.folder() + "/.git"}).exit, 0);
		const programAnswer unpacked = sources.make({"dist"});
		test.check("it says that it takes a checkout, and not that files have changed", unpacked.exit == 2
			&& unpacked.complains("takes a git checkout") && !unpacked.complains("these files"), unpacked.all());
	}

	void privateWords(testCase& test) {
		const toySources sources(test);
		commitAll(test, sources);
		test.answers("without a list it fails", sources.make({"check-release"}), 2, "there is no .private-words");
		test.write("my words", "acme corp\n~/secret\n\\bqz_\n");
		const Strings check = {"check-release", "PRIVATE_WORDS=" + test.pathOf("my words")};
		test.answers("clean files pass", sources.make(check), 0, "no word of");
		test.write("sources/notes.txt", "one\nmade at Acme Corp\n");
		test.answers("a word is found in any letter case, before the file is added", sources.make(check), 2,
			"notes.txt:2:made at Acme Corp");
		files::removeFile("sources/notes.txt");
		test.write("sources/docs/qz_plan.md", "\n");
		test.answers("and in the name of a file", sources.make(check), 2, "docs/qz_plan.md");
		files::removeFile("sources/docs/qz_plan.md");
		test.append("my words", "\n");
		test.answers("an empty line, which would match everything, is refused", sources.make(check), 2, "empty line");
	}

	const testGroup GROUP("install", {{"one version", oneVersion}, {"the archive", archive},
		{"private words", privateWords}});
}
