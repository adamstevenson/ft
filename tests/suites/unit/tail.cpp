// ft tail: only what is new since the last read, across truncation and rotation.
#include "files.h"
#include "process.h"
#include "recordMode.h"
#include "testCase.h"

namespace {
	std::string hundredLines() {
		std::string lines;
		for(int number = 1; number <= 100; number++) lines += "line " + std::to_string(number) + "\n";
		return lines;
	}

	void newLines(testCase& test) {
		test.write("app.log", hundredLines());
		const programAnswer first = test.ft({"--relative-to", test.folder(), "tail", "--lines", "5", test.pathOf("app.log")},
			{.folder = "/"});
		test.check("tail's first read shows the last lines and says so", first.exit == 0
			&& text::startsWith(first.output, "app.log: first read") && first.says("line 96\n") && first.says("line 100\n")
			&& !first.says("line 95\n"), first.all());
		const Strings cursors = files::matching(process::environmentValue("XDG_STATE_HOME") + "/ft/tail/*");
		test.check("tail keeps its cursor under XDG_STATE_HOME/ft/tail", cursors.size() == 1, text::join(" ", cursors));
		const programAnswer nothing = test.ft({"tail", "app.log"});
		test.check("tail with nothing new says so and exits 2", nothing.exit == 2
			&& text::startsWith(nothing.output, "app.log: no new lines since the last read"), nothing.all());

		test.append("app.log", "ERROR boom\nPHP Warning:  bad offset\nplain\nhalf");
		const programAnswer added = test.ft({"tail", "app.log"});
		test.check("tail then shows only the new complete lines", text::startsWith(added.output, "app.log: 3 new lines")
			&& added.says("ERROR boom") && !added.says("line 100") && !added.says("half"), added.all());
		test.check("tail counts the levels of the lines it returns", added.says("levels: 1 ERROR, 1 PHP Warning"),
			added.output);
		test.append("app.log", " done\nWARN slow\n");
		const recordedCall record = recordedCall::of(test, {"tail", test.pathOf("app.log")});
		test.check("tail finishes a half-written line on the next read, and records the lines themselves as data",
			record.data == "half done\nWARN slow\n" && text::isOneOf(test.pathOf("app.log"), record.files), record.printed);
	}

	void replacedFiles(testCase& test) {
		test.write("app.log", hundredLines());
		test.ft({"tail", "app.log"});
		test.write("app.log", "fresh 1\nfresh 2\n");
		const programAnswer shrunk = test.ft({"tail", "app.log"});
		test.check("tail says when a file shrank, and reads it from the start", shrunk.says("truncated")
			&& shrunk.says("fresh 1"), shrunk.all());
		test.write("app.log.new", "rotated 1\n");
		files::rename("app.log.new", "app.log");
		const programAnswer rotated = test.ft({"tail", "app.log"});
		test.check("tail says when a file was replaced, and reads the new one from the start", rotated.says("replaced")
			&& rotated.says("rotated 1"), rotated.all());
		const programAnswer named = test.ft({"tail", "--cursor", "mine", "--pattern", "rot", "app.log"});
		test.check("tail keeps a separate cursor per name, and pattern filters", named.says("first read")
			&& named.says("rotated 1"), named.all());
	}

	const testGroup GROUP("unit", {{"tail of new lines", newLines}, {"tail of replaced files", replacedFiles}});
}
