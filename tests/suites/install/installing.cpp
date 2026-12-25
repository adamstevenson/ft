// install.sh and make install: what they put where, what they say, and what they leave alone.
#include "files.h"
#include "toySources.h"

namespace {
	void everyPart(testCase& test) {
		const toySources sources(test);
		const programAnswer run = sources.run("install.sh");
		test.check("it ends well and has nothing to complain of", run.exit == 0 && run.errors.empty(), run.all());
		test.same("the six programs are there", toySources::namesIn(sources.bin()),
			"codeloop ft ft-full ft-hook ft-mcp leanft");
		test.check("they can be run", files::isExecutable(sources.bin() + "/leanft"));
		test.check("the build itself is not shown", !run.says("c++") && run.lines().size() <= 10, run.output);
		test.check("the next step of each part is",
			run.says("claude mcp add --scope user ftmcp -- " + sources.bin() + "/ft-mcp") && run.says("'ft help'")
				&& run.says("'ft-hook on'") && run.says("'leanft on'") && run.says("'codeloop --help'"), run.output);
		test.check("a bin folder off the PATH is named", run.says(sources.bin() + " is not on your PATH"), run.output);
		test.same("Claude Code's settings are left alone", toySources::namesIn(sources.home()), ".local");
		test.same("neither claude nor a program was called", sources.calls(), "");
		const programAnswer version = programAnswer::of({sources.bin() + "/ft", "--version"});
		test.same("the version is the one of the file VERSION", version.output, test.read("sources/VERSION"));
		test.same("and it may be run again", sources.run("install.sh").exit, 0);
	}

	void chosenParts(testCase& test) {
		const toySources sources(test);
		programAnswer run = sources.run("install.sh", {"--parts", "hook"});
		test.same("one part is one program", toySources::namesIn(sources.bin()), "ft-hook");
		test.check("nothing is said of the others", run.exit == 0 && !run.says("ft-mcp") && !run.says("leanft"), run.all());
		test.check("and nothing built of them", !files::exists(sources.folder() + "/build/ft"));

		run = sources.run("install.sh", {"--parts=mcp,leanft", "--prefix=~/own place"});
		test.same("ft-full comes with the server; ~ and a space in the folder are fine",
			toySources::namesIn(sources.home() + "/own place/bin"), "ft-full ft-mcp leanft");
		test.check("and quoted where a command is shown", run.says("ftmcp -- '" + sources.home() + "/own place/bin/ft-mcp'"),
			run.output);

		test.makeFolder("elsewhere");
		run = programAnswer::ofShell("cd elsewhere && PARTS=ft PREFIX=here " + sources.folder() + "/install.sh");
		test.same("the environment chooses as well, and a relative folder is one from here",
			toySources::namesIn("elsewhere/here/bin"), "ft ft-full");
	}

	void whatItRefuses(testCase& test) {
		const toySources sources(test);
		test.answers("a part there is none of", sources.run("install.sh", {"--parts", "ft gui"}), 1, "no part 'gui'");
		test.answers("no part", sources.run("install.sh", {"--parts="}), 1, "names no part");
		test.answers("an option there is none of", sources.run("install.sh", {"--force"}), 1, "no option '--force'");
		test.answers("an option without its value", sources.run("install.sh", {"--prefix"}), 1, "--prefix needs a value");
		test.answers("a registration without the server", sources.run("install.sh", {"--register", "--parts=ft"}), 1,
			"--register is for the part mcp");
		test.answers("make refuses such a part too", sources.make({"install", "PARTS=ft gui"}), 2, "no part 'gui'");
		test.check("nothing was built or installed",
			!files::exists(sources.folder() + "/build/ft") && !files::exists(sources.home() + "/.local"));
		test.answers("--help is no error", sources.run("install.sh", {"--help"}), 0, "usage: ./install.sh");
	}

	void registering(testCase& test) {
		const toySources sources(test);
		const std::string server = sources.bin() + "/ft-mcp";
		programAnswer run = sources.run("install.sh", {"--register"});
		test.same("claude has the server", sources.registered(), server);
		test.check("for every project", text::contains(sources.calls(), "claude mcp add --scope user ftmcp -- " + server));
		test.check("and the command for it is not shown", run.exit == 0 && !run.says("claude mcp add"), run.all());
		test.check("but when the tools are there", run.says("Sessions that start from now on have its tools"), run.output);

		run = sources.run("install.sh", {"--register", "--parts=mcp"});
		test.answers("a second time says so", run, 0, "is registered with Claude Code already");
		test.check("and there is no next step", !run.says("Next"), run.output);
		test.check("and adds nothing", !text::contains(sources.calls(), "mcp add"));

		sources.registerServer("/opt/other/ft-mcp");
		run = sources.run("install.sh", {"--register"});
		test.answers("another program under that name is refused", run, 1, "'claude mcp remove ftmcp' takes it out");
		test.same("and stays", sources.registered(), "/opt/other/ft-mcp");
	}

	void registeringWithoutClaude(testCase& test) {
		const toySources sources(test);
		const programAnswer run = programAnswer::ofShell("rm programs/claude; PATH=/usr/bin:/bin; "
			"command -v claude && exit 9; sources/install.sh --register");
		if(run.exit == 9) return;
		test.check("it is told before the build, with the command for later", run.exit == 1
			&& run.complains("which is not on the PATH. Nothing was built")
			&& run.complains("claude mcp add --scope user ftmcp -- " + sources.bin() + "/ft-mcp"), run.all());
		test.check("and nothing was built", !files::exists(sources.folder() + "/build/ft"));
	}

	void failedBuild(testCase& test) {
		const toySources sources(test);
		test.write("sources/src/programs/leanft.cpp", "int main() { return missingName; }\n");
		const programAnswer run = sources.run("install.sh");
		test.check("the log is shown and named", run.exit == 1 && run.complains("missingName")
			&& run.complains(sources.folder() + "/build/install.log"), run.all());
		test.check("nothing is installed", !files::exists(sources.bin()));
		test.check("and nothing said of a next step", !run.says("Next"), run.output);
	}

	void makeAlone(testCase& test) {
		const toySources sources(test);
		const std::string prefix = "PREFIX=" + test.pathOf("made");
		test.same("make install", sources.make({"install", prefix, "PARTS=ft mcp"}).exit, 0);
		test.same("installs the parts it is given", toySources::namesIn("made/bin"), "ft ft-full ft-mcp");
		test.write("made/bin/other", "");
		sources.make({"uninstall", prefix, "PARTS=ft"});
		test.same("make uninstall keeps ft-full for the server", toySources::namesIn("made/bin"), "ft-full ft-mcp other");
		sources.make({"uninstall", prefix});
		test.same("and nothing of ft after that", toySources::namesIn("made/bin"), "other");
		test.same("it may be run again", sources.make({"uninstall", prefix}).exit, 0);
		test.same("only files are touched", sources.calls(), "");
	}

	const testGroup GROUP("install", {{"every part", everyPart}, {"chosen parts", chosenParts},
		{"what it refuses", whatItRefuses}, {"registering", registering},
		{"registering without claude", registeringWithoutClaude}, {"a failed build", failedBuild},
		{"make alone", makeAlone}});
}
