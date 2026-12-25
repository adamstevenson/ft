// The files that a step of ft_pipe hands on, and how a filter on it narrows them.
#include "basedCalls.h"
#include "files.h"
#include "process.h"
#include "regex.h"

namespace {
	using basedCalls::pipeInBase;
	using basedCalls::step;
	using reply = mcpClient::reply;

	const Json HASHED = step("hash", {{"pipe", "files"}});

	void listedFiles(testCase& test) {
		test.write("two.php", "<?php\n$two = 2;\n");
		test.write("decl.php", "<?php\nfunction alpha() {\n\treturn 1;\n}\n");
		test.write("upper.php", "<?php\necho strtoupper(stream_get_contents(STDIN));\n");
		reply run = pipeInBase({step("grep", {{"pattern", "function"}, {"files", Json::list({"*.php"})},
			{"files_only", true}}),
			step("outline", {{"pipe", "files"}})});
		test.check("pipe files hands each listed file to a one-file tool, like xargs",
			!run.isError && run.says("function alpha") && !run.says("upper.php"), run.text);
		run = pipeInBase({step("ls", {{"paths", Json::list({"."})}, {"include", "two*"}}),
			step("grep", {{"pipe", "files"}, {"pattern", "\\$two"}})});
		test.check("pipe files hands an ls listing to grep, which reads the real file",
			!run.isError && regex::matches("~ in two\\.php\\n2:\\$two = 2;$~m", run.text), run.text);
	}

	void writePicked(testCase& test) {
		for(const std::string name : {"a.log", "keep.txt", "two words.log", "deep/a.log", "deep/a.log.old",
			"deep/keep.txt"}) {
			test.write(name, "text of " + name + "\n", 0644);
		}
	}

	// Every file below the folder, less what the filter leaves out.
	Json allPicked(const std::string& filter) {
		return step("ls", {{"paths", Json::list({"."})}, {"recursive", true}, {"filter", filter}});
	}

	// Whether each of these files has the mode.
	bool haveMode(const Strings& names, mode_t mode) {
		for(const std::string& name : names) {
			const auto status = files::status(name);
			if(!status || (status->st_mode & 0777) != mode) return false;
		}
		return true;
	}

	void filteredListings(testCase& test) {
		writePicked(test);
		reply run = pipeInBase({allPicked("\\.log\\b(?!\\.)"), step("chmod", {{"pipe", "files"}, {"mode", "600"}})});
		test.check("a filter narrows the files a step hands on to those in the lines it kept",
			!run.isError && run.says("— 3 files in")
			&& haveMode({"a.log", "two words.log", "deep/a.log"}, 0600)
			&& haveMode({"keep.txt", "deep/a.log.old", "deep/keep.txt"}, 0644), run.text);
		run = pipeInBase({allPicked("deep/a\\.log$|\\sdeep/a\\.log\\b(?!\\.)|^deep/a\\.log\\s"), HASHED});
		test.check("a name is not taken for the end of a longer path", run.says("— 1 file in"), run.text);
		run = pipeInBase({step("find", {{"paths", Json::list({"."})}, {"filter", "no such row"}}), HASHED});
		test.check("a filter that keeps nothing hands on no file",
			run.isError && run.says("the previous step named no file"), run.text);
		test.makeFolder("other");
		run = pipeInBase({step("find", {{"paths", Json::list({"."})}, {"type", "d"}, {"filter", "deep"}}),
			step("ls", {{"pipe", "files"}})});
		test.check("folders are narrowed alike",
			!run.isError && run.says("— 1 path in") && run.says("\n3 files, "), run.text);
	}

	void filteredReads(testCase& test) {
		writePicked(test);
		reply run = pipeInBase({step("grep", {{"files", Json::list({"."})}, {"recursive", true}, {"pattern", "text of"},
			{"filter", "keep"}}), HASHED});
		test.check("a filtered grep hands on the files of the rows kept", run.says("— 2 files in"), run.text);
		run = pipeInBase({step("show", {{"files", Json::list({"a.log", "keep.txt"})}, {"filter", "of keep"}}), HASHED});
		test.check("a filtered show of several files hands on those of the lines kept", run.says("— 1 file in"), run.text);
		run = pipeInBase({step("show", {{"file", "keep.txt"}, {"filter", "text"}}), HASHED});
		test.check("and one of a single file still hands on that file, which its lines do not name",
			run.says("— 1 file in"), run.text);
	}

	void filteredRuns(testCase& test) {
		if(process::find("php").empty()) return;
		writePicked(test);
		const reply run = pipeInBase({step("run", {{"code", R"(echo "a.log\nkeep.txt\n";)"}, {"filter", "no such row"}}),
			HASHED});
		test.check("nor does it read files out of the lines shown to fit the pattern to",
			run.isError && run.says("the previous step named no file"), run.text);
	}

	const testGroup GROUP("mcp", {{"files listed for the next step", listedFiles},
		{"a listing narrowed by a filter", filteredListings},
		{"reads narrowed by a filter", filteredReads}, {"a run narrowed by a filter", filteredRuns}});
}
