// The stdin of a step of ft_pipe: a saved output's name, or text; and the note on a program that found nothing there.
#include "basedCalls.h"
#include "files.h"
#include "process.h"
#include "regex.h"

namespace {
	using basedCalls::callInBase;
	using basedCalls::parameters;
	using basedCalls::pipeInBase;
	using basedCalls::step;
	using reply = mcpClient::reply;

	// printer.php prints 3 and 1, reader.php what is on its stdin, and counted.php adds an x to runs.txt when it runs.
	void writePrograms(testCase& test) {
		test.write("reader.php", R"(<?php echo 'read ', json_encode(stream_get_contents(STDIN)), "\n";)");
		test.write("printer.php", R"(<?php echo "3\n1\n";)");
		test.write("counted.php", "<?php file_put_contents('" + test.pathOf("runs.txt")
			+ R"(', 'x', FILE_APPEND); echo "PASS a\n";)");
	}

	Json printer(parameters given = {}) {
		return step("run", {{"file", "printer.php"}}).with(Json::object(given));
	}

	Json reader(parameters given = {}) {
		return step("run", {{"file", "reader.php"}}).with(Json::object(given));
	}

	Json counted(parameters given = {}) {
		return step("run", {{"file", "counted.php"}}).with(Json::object(given));
	}

	Json from(const std::string& name) {
		return Json::object({{"from", name}});
	}

	const std::string PRINTED = R"(read "3\n1\n")";

	void savedNames(testCase& test) {
		if(process::find("php").empty()) return;
		writePrograms(test);
		const Json saved = printer({{"as", "extract"}});
		reply run = pipeInBase({saved, reader({{"stdin", "extract"}})});
		test.check("stdin naming a saved output feeds the step that output",
			!run.isError && run.says(PRINTED) && run.says("# run reader.php < extract — 2 lines in"), run.text);
		test.check("and one note gives the canonical form",
			regex::matches("~^note: steps\\[1\\] \\(run\\): stdin \"extract\" was read"
			" as the saved output of that name: from:\"extract\", pipe:\"text\"$~m", run.text), run.text);
		run = pipeInBase({saved, reader({{"stdin", from("extract")}})});
		test.check("stdin as {from} feeds the step that output too", !run.isError && run.says(PRINTED), run.text);
		test.check("and its note shows the object it read",
			regex::matches("~^note: steps\\[1\\] \\(run\\): stdin \\{\"from\":\"extract\"\\}"
			" was read as the saved output of that name: from:\"extract\", pipe:\"text\"$~m", run.text), run.text);
	}

	void placeholders(testCase& test) {
		if(process::find("php").empty()) return;
		writePrograms(test);
		for(const std::string placeholder : {"{extract}", "#{extract}", "${extract}", "{{extract}}", "$extract",
			"from:extract", "from: extract"}) {
			const reply run = pipeInBase({printer({{"as", "extract"}}), reader({{"stdin", placeholder}})});
			test.check("stdin " + placeholder + ", a placeholder for a saved output, feeds the step that output",
				!run.isError && run.says(PRINTED) && run.says("was read as the saved output of that name"), run.text);
		}
	}

	void otherReaders(testCase& test) {
		if(process::find("php").empty()) return;
		writePrograms(test);
		const Json saved = printer({{"as", "extract"}});
		reply run = pipeInBase({saved, reader({{"stdin", "extracts"}}), printer({{"as", "extracts"}})});
		test.check("stdin no earlier step saved under that name is literal text, with no note",
			!run.isError && run.says("read \"extracts\"") && !run.says("note:"), run.text);
		run = pipeInBase({saved, step("grep", {{"stdin", "extract"}, {"pattern", "3"}})});
		test.check("stdin naming a saved output feeds a tool with no stdin of its own",
			!run.isError && run.says("# grep 3 < extract"), run.text);
		run = pipeInBase({saved,
			step("each", {{"stdin", "extract"}, {"step", printer({{"args", Json::list({"{item}"})}})}})});
		test.check("stdin naming a saved output gives ft_each its items",
			!run.isError && run.says("2 items: 2 ok"), run.text);
		run = pipeInBase({saved, reader({{"pipe", "text"}, {"stdin", "__FROM_extract__"}})});
		test.check("a step that pipes text is fed by the step before it, whatever its stdin",
			!run.isError && run.says(PRINTED) && !run.says("note:"), run.text);
	}

	// Whether it is refused with these words before counted.php ran.
	void checkUnrun(testCase& test, const std::string& label, std::initializer_list<Json> steps, const Strings& words) {
		const reply run = pipeInBase(steps);
		bool holds = run.isError && !files::exists("runs.txt");
		for(const std::string& word : words) holds = holds && run.says(word);
		test.check(label, holds, run.text);
		files::removeFile("runs.txt");
	}

	void namesNotSaved(testCase& test) {
		if(process::find("php").empty()) return;
		writePrograms(test);
		const reply control = pipeInBase({counted()});
		if(control.isError || test.read("runs.txt") != "x") test.stop("counted.php leaves no trace: " + control.text);
		files::removeFile("runs.txt");

		reply run = pipeInBase({counted({{"as", "extract"}}), counted({{"as", "load"}}), reader({{"stdin", from("nope")}})});
		test.check("stdin as {from} with a name nothing saved is refused before anything runs, naming what is saved",
			run.isError && !files::exists("runs.txt") && run.says("extract, load")
			&& text::startsWith(run.text, "steps[2]: stdin {\"from\":\"nope\"} names no saved output"), run.text);
		files::removeFile("runs.txt");
		checkUnrun(test, "and says so when no step saved one", {counted(), reader({{"stdin", from("nope")}})},
			{"no earlier step saves one"});
		run = pipeInBase({counted({{"as", "extract"}}), reader({{"stdin", "#{transform}"}})});
		test.check("a placeholder stdin naming nothing saved is refused before anything runs, naming what is saved",
			run.isError && !files::exists("runs.txt") && run.says("extract")
			&& text::startsWith(run.text, "steps[1]: stdin \"#{transform}\" names no saved output"), run.text);
		files::removeFile("runs.txt");
		checkUnrun(test, "stdin as any other object is refused",
			{counted({{"as", "extract"}}), reader({{"stdin", Json::object({{"text", "extract"}})}})},
			{"{\"text\":\"extract\"}"});
		checkUnrun(test, "from and stdin naming two outputs are refused",
			{counted({{"as", "one"}}), counted({{"as", "two"}}), reader({{"from", "one"}, {"stdin", "two"}})}, {"one", "two"});
	}

	void loops(testCase& test) {
		if(process::find("php").empty()) return;
		writePrograms(test);
		const Json inner = reader({{"stdin", "extract"}, {"args", Json::list({"{item}"})}});
		const std::vector<std::pair<std::string, Json>> looping = {{"each", Json::object({{"items", Json::list({"x"})}})},
			{"retry", Json::object({{"attempts", 1}})}};
		for(const auto& [tool, own] : looping) {
			checkUnrun(test, "a step inside " + tool + " whose stdin names a saved output is refused, not fed the name",
				{counted({{"as", "extract"}}), step(tool, {{"step", inner}}).with(own)}, {"extract"});
			const Json fedObject = inner.with(Json::object({{"stdin", from("x")}}));
			const reply run = callInBase("ft_" + tool, Json::object({{"step", fedObject}}).with(own));
			test.check("ft_" + tool + " refuses a step whose stdin is an object", run.isError && run.says("stdin is text"),
			run.text);
		}
	}

	void callsWithObjects(testCase& test) {
		writePrograms(test);
		const std::vector<std::pair<std::string, Json>> calls = {{"ft_run", Json::object({{"file", "reader.php"}})},
			{"ft_exec", Json::object({{"command", "sort"}})},
			{"ft_each", Json::object({{"step", step("show", {{"file", "{item}"}})}})}};
		const bool hasPhp = !process::find("php").empty();
		for(const auto& [tool, own] : calls) {
			if(tool == "ft_run" && !hasPhp) continue;
			const reply run = callInBase(tool, own.with(Json::object({{"stdin", from("x")}})));
			test.check(tool + " refuses an object as stdin", run.isError && run.says("stdin is text"), run.text);
		}
	}

	const std::string NO_INPUT = "pipe:\"text\" feeds it the output before it";

	void emptyInput(testCase& test) {
		if(process::find("php").empty()) return;
		writePrograms(test);
		const Json saved = printer({{"as", "extract"}});
		reply run = pipeInBase({printer(), reader(), reader()});
		test.check("a program step that read an empty stdin gets one note a call, naming pipe", !run.isError
			&& text::countOf(run.text, NO_INPUT) == 1
			&& regex::matches("~^note: steps\\[1\\] \\(run\\): [^\\n]*no input~m", run.text), run.text);
		run = pipeInBase({step("exec", {{"command", "php"}, {"args", Json::list({"printer.php"})}}),
			step("exec", {{"command", "sort"}})});
		test.check("an ft_exec step gets it too", run.says(NO_INPUT), run.text);
		run = pipeInBase({saved, reader()});
		test.check("and so does one after an output saved that no step reads", run.says(NO_INPUT), run.text);
		run = pipeInBase({saved, reader({{"stdin", ""}})});
		test.check("there even when its stdin was given empty", run.says(NO_INPUT), run.text);
	}

	void inputNotMissed(testCase& test) {
		if(process::find("php").empty()) return;
		writePrograms(test);
		const std::vector<std::pair<std::string, Json>> quiet = {
			{"programs that read no stdin", Json::list({printer(), printer()})},
			{"an output an earlier step saved and a later one reads",
				Json::list({printer({{"as", "extract"}}), reader(), step("grep", {{"from", "extract"}, {"pattern", "3"}})})},
			{"a stdin given as text", Json::list({printer(), reader({{"stdin", "mine"}})})},
			{"a stdin given empty", Json::list({printer(), reader({{"stdin", ""}})})},
			{"the first step", Json::list({reader(), printer()})},
			{"a step piped text", Json::list({printer(), reader({{"pipe", "text"}})})},
		};
		for(const auto& [kind, steps] : quiet) {
			const reply run = callInBase("ft_pipe", {{"steps", steps}});
			test.check("no such note for " + kind, !run.isError && !run.says(NO_INPUT), run.text);
		}
	}

	const testGroup GROUP("mcp", {{"stdin that names a saved output", savedNames}, {"placeholders as stdin", placeholders},
		{"stdin of other steps", otherReaders}, {"stdin that names nothing saved", namesNotSaved},
		{"stdin inside a loop", loops},
		{"an object as stdin", callsWithObjects}, {"programs that found no input", emptyInput},
		{"programs that missed no input", inputNotMissed}});
}
