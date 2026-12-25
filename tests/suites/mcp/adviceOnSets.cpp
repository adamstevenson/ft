// What a session is told of files that belong together: two folders or archives listed one after the other, and files
// moved by name out of a folder that leave one named like them.
#include "files.h"
#include "mcpCalls.h"

namespace {
	using mcpCalls::basedTools;
	using mcpCalls::step;

	const std::string PAIR_WORDS = "listed in this session";

	void writeFolders(testCase& test) {
		for(const std::string folder : {"data", "before"}) {
			for(const std::string name : {"a.csv", "b.csv", "sub/c.csv"}) test.write(folder + "/" + name, "x\n");
		}
		for(const std::string name : {"a.csv", "q.csv", "r.csv", "s.csv", "t.csv"}) test.write("other/" + name, "x\n");
	}

	// The notes on pairs in the answer to one call, the first of its session.
	Strings pairNotesOf(testCase& test, const std::string& tool, const Json& arguments) {
		mcpClient server(basedTools(test).options());
		return server.notesOf(tool, arguments, PAIR_WORDS);
	}

	Json pathsOf(testCase& test, const std::string& first, const std::string& second) {
		return Json::object({{"paths", Json::list({test.pathOf(first), test.pathOf(second)})}});
	}

	// Two folders listed in one session are being compared: the reply names the byte comparison.
	void pairOfFolders(testCase& test) {
		writeFolders(test);
		mcpClient server(basedTools(test).options());
		server.call("ft_ls", Json::object({{"paths", Json::list({"data"})}, {"base", test.folder()}}));
		const Json before = Json::object({{"paths", Json::list({test.pathOf("before")})}});
		const Strings notes = server.notesOf("ft_find", before, PAIR_WORDS);
		const std::string note = mcpCalls::textAt(notes, 0);
		test.check("a second folder listed with the same file names gets the byte comparison named", notes.size() == 1
			&& text::contains(note, "hold 3 files under the same names") && text::contains(note,
				"ft_diff file=\"" + test.pathOf("data") + "\" against=\"" + test.pathOf("before") + "\""),
			text::join(" | ", notes));
		test.check("the pair is named once", server.notesOf("ft_ls", pathsOf(test, "before", "data"), PAIR_WORDS).empty());
	}

	void foldersUnlike(testCase& test) {
		writeFolders(test);
		test.check("a folder beside its own subfolder is no pair",
			pairNotesOf(test, "ft_ls", pathsOf(test, "data", "data/sub")).empty());
		test.check("two folders sharing one name of five are no pair",
			pairNotesOf(test, "ft_ls", pathsOf(test, "data", "other")).empty());
	}

	Strings notesOnArchives(testCase& test, const Json& firstStep, const Json& secondStep) {
		return pairNotesOf(test, "ft_pipe",
			Json::object({{"base", test.folder()}, {"steps", Json::list({firstStep, secondStep})}}));
	}

	void pairOfArchives(testCase& test) {
		writeFolders(test);
		test.write("one.txt", "x");
		const programAnswer packed = programAnswer::ofShell(
			"tar czf app-1.4.tar.gz data && tar czf app-1.5.tar.gz data && tar czf unlike.tar.gz one.txt");
		if(packed.exit != 0) test.stop("cannot pack: " + packed.all());
		const Json first = step("archive", {{"action", "list"}, {"archive", "app-1.4.tar.gz"}});
		const Json second = step("ft_archive", {{"action", "list"}, {"archive", "app-1.5.tar.gz"}});
		const Strings notes = notesOnArchives(test, first, second);
		test.check("two archives listed as pipe steps get archive compare named", notes.size() == 1
			&& text::contains(mcpCalls::textAt(notes, 0), "ft_archive action=\"compare\""), text::join(" | ", notes));
		test.check("two archives that share no member are no pair",
			notesOnArchives(test, first, step("archive", {{"action", "list"}, {"archive", "unlike.tar.gz"}})).empty());
	}

	void joinedArguments(testCase& test) {
		test.write("one.txt", "x");
		const basedTools tools(test);
		mcpClient::reply run = tools.call("ft_grep",
			{{"files", Json::list({"one.txt"})}, {"pattern", "x"}, {"matches", Json::list({"zzz"})}});
		test.check("ft_grep searches for pattern and matches together", run.says("\n1:x"), run.text);
		std::string log;
		for(int line = 0; line < 60; line++) {
			log += text::format("10.0.0.1 - - [27/Nov/2026:10:00:%02d +0000] \"GET /a HTTP/1.1\" %d %d\n",
				line, 200 + 303 * (line % 2), 512 + line);
		}
		test.write("access.log", log);
		run = tools.pipe({step("grep",
			{{"files", Json::list({"access.log"})}, {"pattern", " 5\\d\\d\\b"}, {"as", "failed"}})});
		test.check("a saved step still says that its number pattern mixes fields",
			run.says("so it mixes fields: where="), run.text);
		run = mcpSuite::callTool("ft_json",
			Json::object({{"stdin", R"([{"a":1,"b":2,"c":3}])"}, {"pick", Json::list({"a", "c"})}}));
		test.check("ft_json pick takes a list of keys", run.says(R"([0] = {"a":1,"c":3})"), run.text);
	}

	Json moveOf(const std::string& from, const std::string& to) {
		return Json::object({{"from", from}, {"to", to}});
	}

	void filesLeftBehind(testCase& test) {
		const std::string words = "though ending like the";
		const Strings dated = {"invoice-2026-03-02.csv", "invoice-2026-03-14.csv", "receipt-2025-11-18.csv",
			"invoice 2026-01-22.csv"};
		for(const std::string& name : dated) test.write("inbox/" + name, name);
		for(const std::string name : {"notes.txt", "2026-04-01-totals.csv"}) test.write("inbox/" + name, name);
		const std::string inbox = test.pathOf("inbox");
		mcpClient server(basedTools(test).options());
		const Json first = moveOf("inbox/" + dated[0], "ledger/" + dated[0]).with(
			Json::object({{"base", test.folder()}, {"parents", true}}));
		test.check("one file moved by name says nothing of the others", server.notesOf("ft_mv", first, words).empty());
		const Json later = Json::object({{"base", test.folder()}, {"moves", Json::list({
			moveOf("inbox/" + dated[1], "ledger/" + dated[1]), moveOf("inbox/" + dated[2], "ledger/" + dated[2])})}});
		const Strings notes = server.notesOf("ft_mv", later, words);
		test.check("moves by name out of one folder name the file left there that ends like them, and no other",
			notes.size() == 1 && notes[0] == "still in " + inbox + "/ though ending like the 3 files taken out of it by name"
				" (9999-99-99.csv, 9 for any digit): invoice 2026-01-22.csv; if the task means these too, they are"
				" still to do", text::join(" | ", notes));
		const Json removal = Json::object({{"paths", Json::list({inbox + "/notes.txt"})}});
		test.check("a file with another ending adds no note", server.notesOf("ft_rm", removal, words).empty());
		const Json last = moveOf(inbox + "/" + dated[3], test.pathOf("ledger") + "/");
		test.check("nor does the move of the last one", server.notesOf("ft_mv", last, words).empty());
	}

	// One of the files taken has its date elsewhere in its name, and one that ends like the others is left.
	void fileTakenThatIsUnlike(testCase& test) {
		const std::string words = "by name";
		const Strings names = {"2026-04-01-totals.csv", "invoice-2026-03-02.csv", "invoice-2026-03-14.csv",
			"receipt-2025-11-18.csv"};
		const std::string inbox = test.pathOf("mixed");
		const std::string ledger = test.pathOf("mixedLedger");
		Json moves = Json::list();
		Json misplacedMoves = Json::list();
		Json taken = Json::list();
		for(const std::string& name : names) {
			test.write("mixed/" + name, name);
			moves.push(moveOf(inbox + "/" + name, ledger + "/" + name));
			misplacedMoves.push(moveOf(name, ledger + "/" + name));
			taken.push(inbox + "/" + name);
		}
		test.write("mixed/invoice 2026-01-22.csv", "left");
		mcpClient server(basedTools(test).options());
		const Json refusedSteps = Json::list({step("ls", {{"paths", Json::list({"mixed"})}}),
			step("mv", {{"moves", misplacedMoves}})});
		test.check("a refused step that names files that never were there took nothing",
			server.notesOf("ft_pipe", Json::object({{"base", test.folder()}, {"steps", refusedSteps}}), words).empty());
		const Strings notes = server.notesOf("ft_mv", Json::object({{"moves", moves}, {"parents", true}}), words);
		const std::string note = mcpCalls::textAt(notes, 0);
		test.check("moves by name that took one file ending unlike the rest name it and the one left behind in one note",
			notes.size() == 1 && text::startsWith(note, "2026-04-01-totals.csv was taken out of " + inbox
				+ "/ by name with 3 files that end in 9999-99-99.csv") && text::contains(note,
				"both are to do: put 2026-04-01-totals.csv back, and take invoice 2026-01-22.csv too"), text::join(" | ", notes));

		for(const std::string& name : names) files::copy(ledger + "/" + name, inbox + "/" + name);
		mcpClient another(basedTools(test).options());
		const mcpClient::reply run = another.call("ft_rm", Json::object({{"files", taken}}));
		test.check("a delete by name says so before all else, and is not called done",
			text::startsWith(run.text, "note: 2026-04-01-totals.csv was taken out of")
			&& !run.says("no need to check"), run.text);
	}

	const testGroup GROUP("mcp", {{"a pair of folders", pairOfFolders}, {"folders that are no pair", foldersUnlike},
		{"a pair of archives", pairOfArchives}, {"arguments taken together", joinedArguments},
		{"a file left behind", filesLeftBehind}, {"a file taken that is unlike", fileTakenThatIsUnlike}});
}
