// ft_pipe where a step fails or is handed nothing: what still runs, what the reply keeps of the steps before, and how
// much of a long failure it shows.
#include "basedCalls.h"
#include "regex.h"
#include "startedProgram.h"

#include <unistd.h>

namespace {
	using basedCalls::pipeInBase;
	using basedCalls::step;
	using mcpCalls::tallyOf;
	using reply = mcpClient::reply;

	constexpr std::size_t MOST_BYTES = 40500;
	const std::string TEMPORARY = "ft-pipe-";
	// A program that failed after it had written to both of its streams.
	const std::string FULL_DISK = "import sys\nprint('half a report')\nprint('disk full', file=sys.stderr)\nsys.exit(3)";

	Json python(const std::string& code) {
		return step("exec", {{"command", "python3"}, {"args", Json::list({"-c", code})}});
	}

	Json saved(const Json& given, const std::string& name) {
		return given.with(Json::object({{"as", name}}));
	}

	// Looks for a line that no step here prints.
	Json failing() {
		return step("show", {{"pipe", "text"}, {"around", "/nowhere/"}});
	}

	// Whether these stand in the text in this order.
	bool inOrder(const std::string& text, const Strings& parts) {
		std::size_t from = 0;
		for(const std::string& part : parts) {
			const std::size_t place = text.find(part, from);
			if(place == text::npos) return false;
			from = place + part.size();
		}
		return true;
	}

	void noPids(testCase& test) {
		const std::string marker = "ftmcp-unfed-marker-" + std::to_string(::getpid());
		startedProgram sleeper = startedProgram::sleeper({marker});
		reply run = pipeInBase({python("pass"), step("kill", {{"pipe", "text"}, {"pattern", marker}})});
		test.check("a kill that is piped no pids signals nothing", sleeper.isRunning(), run.text);
		test.check("and says why", !run.isError
			&& run.says("steps[1] (kill): nothing ran, as there are no pids in the 0 lines from steps[0] (exec)"), run.text);
		run = pipeInBase({python("print(' \\n')"), step("kill", {{"pipe", "text"}, {"pattern", marker}})});
		test.check("blank lines are no pids either", sleeper.isRunning() && run.says("there are no pids"), run.text);
		run = pipeInBase({python("pass"),
			step("kill", {{"pipe", "text"}, {"pids", Json::list({static_cast<long long>(sleeper.pid())})}})});
		test.check("pids of its own are still signalled", !run.isError && !sleeper.isRunning(), run.text);
	}

	void noOtherItems(testCase& test) {
		reply run = pipeInBase({python("pass"), step("port", {{"pipe", "text"}}), tallyOf(".")});
		test.check("a port step that is piped nothing lists no port",
			!run.isError && run.says("steps[1] (port): nothing ran, as there are no ports") && run.says("steps[2] did not run"),
			run.text);
		run = pipeInBase({python("pass"), step("port", {{"pipe", "text"}, {"port", 1}})});
		test.check("one with a port of its own looks at that", !run.says("nothing ran"), run.text);
		run = pipeInBase({saved(python("pass"), "none"), step("reach", {{"from", "none"}, {"host", "127.0.0.1"}})});
		test.check("a reach step without targets says so",
			!run.isError && run.says("nothing ran, as there are no targets in the 0 lines of none"), run.text);
		run = pipeInBase({python("pass"), step("reach", {{"pipe", "text"}, {"target", "127.0.0.1:1"}})});
		test.check("one with a target of its own runs", !run.says("nothing ran") && run.says("127.0.0.1:1"), run.text);
		run = pipeInBase({python("pass"), step("http", {{"pipe", "text"}})});
		test.check("and an http step without urls says so", !run.isError && run.says("as there are no urls"), run.text);
	}

	void rowsOfInnerSteps(testCase& test) {
		std::string rows;
		for(int number = 1; number <= 250; number++) rows += "row " + std::to_string(number) + "\n";
		test.write("rows.txt", rows);
		const Json items = Json::list({"rows.txt"});
		const Json search = step("grep", {{"pattern", "row"}, {"files", Json::list({"{item}"})}});
		reply run = pipeInBase({step("each", {{"items", items}, {"step", search}}), tallyOf("^row")});
		test.check("a search inside ft_each hands on every row", run.says("250 values from 250 lines"), run.text);
		run = pipeInBase({step("each", {{"items", items}, {"step", search.plain()}}), tallyOf("^row")});
		test.check("one given as JSON text too", run.says("250 values from 250 lines"), run.text);
		run = pipeInBase({step("each", {{"items", items}, {"step", Json::list({search})}}), tallyOf("^row")});
		test.check("and one given as a list of one", run.says("250 values from 250 lines"), run.text);
		const Json inRetry = step("grep", {{"pattern", "row"}, {"files", items}, {"limit", nullptr}});
		run = pipeInBase({step("retry", {{"step", inRetry}}), tallyOf("^row")});
		test.check("and one inside ft_retry", run.says("250 values from 250 lines"), run.text);
		const Json limited = search.with(Json::object({{"limit", 5}}));
		run = pipeInBase({step("each", {{"items", items}, {"step", limited}}), tallyOf("^row")});
		test.check("a limit the inner step sets still holds", run.says("5 values from 5 lines"), run.text);
		run = pipeInBase({step("each", {{"items", items}, {"step", step("nosuch")}}), tallyOf("^row")});
		test.check("an inner step that is none is still refused", run.isError && run.says("there is no ft_nosuch step"),
			run.text);
	}

	void oneOfTwoPrograms(testCase& test) {
		test.write("bad.py", FULL_DISK + "\n");
		test.write("good.py", "print('whole report')\n");
		const Json names = python("print('good.py\\nbad.py')");
		const Json both = step("run", {{"pipe", "files"}});
		const std::string verdict = "2 files, one call each: 1 failed (bad.py: exit 3)";
		reply run = pipeInBase({names, both});
		test.check("one of two programs that fails is named with its exit", run.says("steps[1] (run): " + verdict + "\n"),
			run.text);
		test.check("and its exit is the step's", regex::matches("~^exits: 0,3$~m", run.text), run.text);
		run = pipeInBase({names, both, tallyOf("report")});
		test.check("a step that feeds another says it too", run.says("steps[1] (run): " + verdict + "\n"), run.text);
		test.check("with the errors and the file they came from", run.says("stderr (1 line):\nbad.py: disk full\n"), run.text);
		test.check("and hands on the output of both", run.says("2 values from 2 lines"), run.text);
		run = pipeInBase({python("print('good.py')"), both});
		test.check("where none failed nothing is said", run.says("1 file, one call each\n") && !run.says("failed"), run.text);
		run = pipeInBase({python("print('good.py')"),
			step("show", {{"pipe", "files"}, {"files", Json::list({"gone.py"})}, {"last", 1}})});
		test.check("a file that a read fails on is named", run.says("2 files, one call each: 1 failed (gone.py: "), run.text);
	}

	void stepsBeforeAFailure(testCase& test) {
		test.write("one.txt", "first words\n");
		test.write("two.txt", "second words\n");
		reply run = pipeInBase({python(FULL_DISK), failing(), step("show", {{"file", "one.txt"}})});
		test.check("the failure of a step comes first, then what the step before it said", !run.isError
			&& inOrder(run.text, {"2 segments: 1 answered, 1 failed\nsteps[1] (show): ", "\nsteps[0] (exec): exit 3 (",
				"\nstderr (1 line):\ndisk full\n----\n", "first words"}), run.text);
		run = pipeInBase({python(FULL_DISK), failing()});
		test.check("also when every segment failed", run.isError && text::startsWith(run.text, "steps[1] (show): ")
			&& inOrder(run.text, {"\nsteps[0] (exec): exit 3 (", "\nstderr (1 line):\ndisk full"}), run.text);
		run = pipeInBase({step("mv", {{"from", "one.txt"}, {"to", "moved.txt"}, {"bogus", 1}}),
			step("show", {{"pipe", "files"}, {"around", "/nowhere/"}})});
		test.check("a move that was done is told of", run.isError && test.read("moved.txt") == "first words\n"
			&& inOrder(run.text, {"steps[1] (show): ", "\nsteps[0] (mv): ", "moved.txt", "\nnote: steps[0] (mv): ft_mv takes no bogus"}),
			run.text);
		run = pipeInBase({step("show", {{"file", "two.txt"}, {"start", 99}}), step("show", {{"file", "two.txt"}, {"around", "/nowhere/"}})});
		test.check("failures with no step before them are lines of their own", run.isError
			&& regex::matches("~^steps\\[0\\] \\(show\\): [^\\n]+\\nsteps\\[1\\] \\(show\\): [^\\n]+$~D", run.text), run.text);
	}

	void longFailures(testCase& test) {
		test.write("one.txt", "first words\n");
		Strings missing;
		for(int number = 1; number <= 300; number++) {
			missing.push_back(text::repeat("long", 40) + std::to_string(number) + ".txt");
		}
		const Json shown = step("show", {{"files", missing}});
		reply run = pipeInBase({shown, step("show", {{"file", "one.txt"}})});
		test.check("a failure of many lines is cut to what a reply holds",
			!run.isError && run.text.size() <= MOST_BYTES && run.says("fit in one answer"), text::part(run.text, -700));
		test.check("beside the answer of a good segment", run.says("1:first words"), text::part(run.text, -700));
		test.check("and its first line comes first", regex::matches("~^2 segments: 1 answered, 1 failed\\nsteps\\[0\\] "
			"\\(show\\): ~", run.text), text::part(run.text, 0, 700));
		run = pipeInBase({shown, shown, step("show", {{"file", "one.txt"}})});
		test.check("a failure that repeats is said once", run.says("steps[1] (show): failed as steps[0] (show) did"),
			text::part(run.text, -700));
	}

	void temporaryNames(testCase& test) {
		reply run = pipeInBase({python("print('words')"), failing()});
		test.check("a failure names piped text as such", run.isError && run.says("no line matching /nowhere/ in (piped)")
			&& !run.says(TEMPORARY), run.text);
		run = pipeInBase({python("print('2026-01-01T10:00:00Z\\n2026-01-01T10:00:00+02:00')"), step("show", {{"pipe", "text"}})});
		test.check("and so does a note", !run.isError && run.says("(piped): its times are written in 2 zones")
			&& !run.says(TEMPORARY), run.text);
	}

	void nullFilters(testCase& test) {
		test.write("one.txt", "first words\n");
		reply run = pipeInBase({step("show", {{"file", "one.txt"}, {"filter", nullptr}})});
		test.check("a step's filter that is null is one not given",
			!run.isError && run.says("1:first words") && !run.says("filter"), run.text);
		run = pipeInBase({step("show", {{"file", "one.txt"}, {"filter", ""}})});
		test.check("an empty one is still refused", run.isError && run.says("filter takes a PCRE"), run.text);
	}

	const testGroup GROUP("mcp", {{"a kill step that is piped no pids", noPids},
		{"other steps that are piped no items", noOtherItems}, {"rows of a step inside a step", rowsOfInnerSteps},
		{"one of two piped programs that fails", oneOfTwoPrograms}, {"steps before one that fails", stepsBeforeAFailure},
		{"failures of many lines", longFailures}, {"names of piped text", temporaryNames},
		{"filters of steps that are null", nullFilters}});
}
