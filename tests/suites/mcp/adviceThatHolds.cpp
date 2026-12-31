// The notes on a call hold when they are given: they name no file that only got another name, that is back in its place or
// that is gone, and the call they recommend does all that the calls before it did.
#include "files.h"
#include "mcpCalls.h"

namespace {
	using mcpCalls::basedTools;
	using mcpCalls::sessionTexts;
	using mcpCalls::textAt;
	using mcpCalls::toolCall;

	// In each note on files taken out of a folder.
	const std::string BY_NAME = "by name";
	const std::string PAIR_WORDS = "listed in this session";
	const std::string POLL_WORDS = "ONE call checks until it holds";

	Json moveOf(const std::string& from, const std::string& to) {
		return Json::object({{"from", from}, {"to", to}});
	}

	Json basedMove(const testCase& test, const std::string& from, const std::string& to) {
		return moveOf(from, to).with(Json::object({{"base", test.folder()}, {"parents", true}}));
	}

	void writeInvoices(testCase& test, const Strings& days) {
		for(const std::string& day : days) test.write("inbox/invoice-2026-03-" + day + ".csv", day);
	}

	void renamedInPlace(testCase& test) {
		writeInvoices(test, {"02", "14", "20"});
		test.makeLink("inbox", "alias");
		mcpClient server(basedTools(test).options());
		Strings notes;
		const auto addNotes = [&](const Json& move) {
			const mcpClient::reply moved = server.call("ft_mv", move);
			test.check("the file is renamed", !moved.isError, moved.text);
			if(moved.says(BY_NAME)) notes.push_back(moved.text);
		};
		addNotes(basedMove(test, "inbox/invoice-2026-03-02.csv", "inbox/acme-invoice-2026-03-02.csv"));
		addNotes(basedMove(test, "inbox/invoice-2026-03-14.csv", "alias/acme-invoice-2026-03-14.csv"));
		addNotes(Json::object({{"base", test.folder()}, {"moves", Json::list({
			moveOf("inbox/invoice-2026-03-20.csv", "inbox/acme-invoice-2026-03-20.csv")})}}));
		test.check("files renamed in their folder are not taken out of it", notes.empty(), text::join(" | ", notes));

		server.call("ft_mv", basedMove(test, "inbox/acme-invoice-2026-03-02.csv", "inbox/done/2026-03-02.csv"));
		const Json second = basedMove(test, "inbox/acme-invoice-2026-03-14.csv", "inbox/done");
		notes = server.notesOf("ft_mv", second, BY_NAME);
		test.check("files moved into a folder below are", notes.size() == 1 && text::contains(notes[0],
			"ending like the 2 files taken out of it by name"), text::join(" | ", notes));
	}

	void putBack(testCase& test) {
		writeInvoices(test, {"02", "14", "20", "28"});
		const std::string odd = "2026-04-01-totals.csv";
		test.write("inbox/" + odd, odd);
		Json moves = Json::list();
		for(const std::string& name : {odd, std::string("invoice-2026-03-02.csv"), std::string("invoice-2026-03-14.csv"),
			std::string("invoice-2026-03-20.csv")}) {
			moves.push(moveOf("inbox/" + name, "ledger/" + name));
		}
		mcpClient server(basedTools(test).options());
		const Json all = Json::object({{"base", test.folder()}, {"moves", moves}, {"parents", true}});
		Strings notes = server.notesOf("ft_mv", all, BY_NAME);
		test.check("the file unlike the others is named", notes.size() == 1 && text::startsWith(notes[0], odd),
			text::join(" | ", notes));
		server.call("ft_mv", basedMove(test, "ledger/" + odd, "inbox/" + odd));
		notes = server.notesOf("ft_mv", basedMove(test, "inbox/invoice-2026-03-28.csv", "ledger/"), BY_NAME);
		test.check("once it is back, the next move does not say that it was taken", notes.empty(),
			text::join(" | ", notes));
	}

	void takenAgain(testCase& test) {
		writeInvoices(test, {"02", "14", "20", "28"});
		mcpClient server(basedTools(test).options());
		const std::string first = "invoice-2026-03-02.csv";
		const std::string second = "invoice-2026-03-14.csv";
		server.call("ft_mv", basedMove(test, "inbox/" + first, "ledger/" + first));
		server.call("ft_mv", basedMove(test, "inbox/" + second, "ledger/" + second));
		server.call("ft_mv", basedMove(test, "ledger/" + first, "inbox/" + first));
		const Strings notes = server.notesOf("ft_mv", basedMove(test, "inbox/" + first, "ledger/" + first), BY_NAME);
		test.check("a file taken, put back and taken again counts once", notes.size() == 1
			&& text::contains(notes[0], "ending like the 2 files taken out of it by name"), text::join(" | ", notes));
	}

	// Reading a name costs more the more digits it has. The first delete earns no look at the names left, the second does,
	// and their difference is what the look costs.
	void manyLeft(testCase& test) {
		constexpr int FILES = 10000;
		constexpr double MOST_SECONDS = 0.1;
		const std::string digits = text::repeat("7", 200);
		const auto nameOf = [&](int number) { return "many/" + digits + text::format("%05d", number) + ".csv"; };
		test.makeFolder("many");
		for(int number = 0; number < FILES; number++) {
			if(!files::write(test.pathOf(nameOf(number)), "")) test.stop("cannot write a file: " + files::lastProblem());
		}
		mcpClient server(basedTools(test).options());
		const auto removal = [&](int number) {
			return Json::object({{"base", test.folder()}, {"paths", Json::list({nameOf(number)})}});
		};
		const auto [first, plainSeconds] = server.measured("ft_rm", removal(0));
		const auto [second, seconds] = server.measured("ft_rm", removal(1));
		test.check("a pile of files left is not named", !first.isError && !second.isError && !second.says(BY_NAME),
			second.text);
		test.check("nor read to its end", seconds - plainSeconds < MOST_SECONDS,
			text::format("%.2fs, and %.2fs without the look", seconds, plainSeconds));
	}

	Json listingOf(const testCase& test, const std::string& folder) {
		return Json::object({{"base", test.folder()}, {"paths", Json::list({folder})}});
	}

	Json archiveListing(const testCase& test, const std::string& archive) {
		return Json::object({{"base", test.folder()}, {"action", "list"}, {"archive", archive}});
	}

	// The names of data/ are read for the comparison with unlike/, and are those of before/ as well.
	void pairWithOneGone(testCase& test) {
		for(const std::string folder : {"data", "before", "after"}) {
			for(const std::string name : {"a.csv", "b.csv"}) test.write(folder + "/" + name, "x\n");
		}
		test.write("unlike/z.csv", "x\n");
		mcpClient server(basedTools(test).options());
		server.call("ft_ls", listingOf(test, "data"));
		server.call("ft_ls", listingOf(test, "unlike"));
		if(!files::rename(test.pathOf("data"), test.pathOf("renamed"))) test.stop(files::lastProblem());
		Strings notes = server.notesOf("ft_ls", listingOf(test, "before"), PAIR_WORDS);
		test.check("a folder that has another name by now is not named", notes.empty(), text::join(" | ", notes));
		notes = server.notesOf("ft_ls", listingOf(test, "after"), PAIR_WORDS);
		test.check("and the pair of two that are there still is", notes.size() == 1
			&& text::contains(notes[0], "ft_diff file=\"" + test.pathOf("before") + "\" against=\"" + test.pathOf("after")
				+ "\""), text::join(" | ", notes));
	}

	void archivesWithOneGone(testCase& test) {
		for(const std::string name : {"data/a.csv", "data/b.csv", "unlike/z.csv"}) test.write(name, "x\n");
		const programAnswer packed = programAnswer::ofShell(
			"tar czf one.tar.gz data && tar czf two.tar.gz data && tar czf unlike.tar.gz unlike");
		if(packed.exit != 0) test.stop("cannot pack: " + packed.all());
		mcpClient server(basedTools(test).options());
		server.call("ft_archive", archiveListing(test, "one.tar.gz"));
		server.call("ft_archive", archiveListing(test, "unlike.tar.gz"));
		if(!files::removeFile(test.pathOf("one.tar.gz"))) test.stop(files::lastProblem());
		const Strings notes = server.notesOf("ft_archive", archiveListing(test, "two.tar.gz"), PAIR_WORDS);
		test.check("an archive that is gone is not named", notes.empty(), text::join(" | ", notes));
	}

	const Strings STEMS = {"a", "b", "c"};

	// The third reply to calls that differ in the file alone.
	std::string thirdOf(testCase& test, const std::string& tool, const std::string& parameter, const Json::Object& others) {
		std::vector<toolCall> calls;
		for(const std::string& stem : STEMS) {
			test.write(stem + ".txt", stem + " one\n" + stem + " two\n");
			Json file = stem + ".txt";
			if(parameter == "files") file = Json::list({file});
			calls.push_back({tool, Json::object({{parameter, file}, {"base", test.folder()}}).with(others)});
		}
		return textAt(sessionTexts(calls, test.folder()), 2);
	}

	void namesOwnList(testCase& test, const std::string& label, const std::string& third, const std::string& others) {
		test.check(label, text::contains(third, " call takes them all, and the rest: files=[\"a.txt\",\"b.txt\",\"c.txt\"] "
			+ others + " base=\"" + test.folder() + "\"") && !text::contains(third, "ft_each"), third);
	}

	void partsOneByOne(testCase& test) {
		namesOwnList(test, "three reads of one range name files=[...] with that range",
			thirdOf(test, "ft_show", "file", {{"start", 1}, {"end", 40}}), "start=1 end=40");
		namesOwnList(test, "and so do three with a pattern",
			thirdOf(test, "ft_show", "file", {{"around", "/two/"}, {"clip", 80}}), "around=\"/two/\" clip=80");
		namesOwnList(test, "and three maps", thirdOf(test, "ft_show", "file", {{"map", true}}), "map=true");
		const mcpClient::reply all = basedTools(test).call("ft_show",
			{{"files", Json::list({"a.txt", "b.txt", "c.txt"})}, {"start", 2}, {"end", 2}});
		test.check("the call named reads that part of each", !all.isError && all.says("2:a two") && all.says("2:b two")
			&& all.says("2:c two") && !all.says(" one"), all.text);
	}

	void searchesOneByOne(testCase& test) {
		namesOwnList(test, "three searches of one file each name files=[...] with the pattern",
			thirdOf(test, "ft_grep", "files", {{"pattern", "two"}, {"context", 1}}), "pattern=\"two\" context=1");
	}

	void otherLoops(testCase& test) {
		std::vector<toolCall> searches;
		std::vector<toolCall> ranges;
		for(const std::string& stem : STEMS) {
			test.write(stem + ".txt", stem + "\n");
			const Json both = Json::list({"a.txt", stem + ".txt"});
			searches.push_back({"ft_grep", Json::object({{"files", both}, {"pattern", "a"}})});
			ranges.push_back({"ft_show", Json::object({{"file", "a.txt"}, {"end", std::ssize(ranges) + 1}})});
		}
		const std::string searched = textAt(sessionTexts(searches, test.folder()), 2);
		test.check("searches that differ in one of several files are sent to ft_each",
			text::contains(searched, "differ only in files[1]; ONE call runs them all, and the rest: ft_each"), searched);
		const std::string read = textAt(sessionTexts(ranges, test.folder()), 2);
		test.check("and so are reads that differ in their range",
			text::contains(read, "differ only in end; ONE call runs them all, and the rest: ft_each"), read);
	}

	// The note on the second of two such requests, which no server answers.
	std::string pollNote(const Json::Object& options) {
		const Json asked = Json::object({{"url", "http://127.0.0.1:1/"}}).with(options);
		mcpClient server(mcpSuite::serverOptions());
		server.call("ft_http", asked);
		return text::join(" | ", server.notesOf("ft_http", asked, POLL_WORDS));
	}

	void requestsAgain(testCase& test) {
		const std::string waiting = "ft_wait http=\"http://127.0.0.1:1/\" status=200";
		for(const Json::Object& options : {Json::Object(), Json::Object({{"method", "head"}})}) {
			const std::string note = pollNote(options);
			test.check("a request that only reads is sent to ft_wait", text::contains(note, waiting), note);
		}
		const Json headers = Json::list({"Authorization: Bearer x"});
		for(const Json::Object& options : {Json::Object({{"headers", headers}}), Json::Object({{"host", "shop.test"}})}) {
			const std::string note = pollNote(options);
			test.check("one with headers or a host is sent to ft_retry, which sends them too",
				text::contains(note, "ft_retry step={tool:\"http\", ...} until_pattern=") && !text::contains(note, "ft_wait"),
				note);
		}
		for(const std::string method : {"POST", "PUT", "PATCH", "delete"}) {
			const std::string note = pollNote({{"method", method}, {"headers", headers}});
			test.check("a request that writes is not to be repeated: " + method, note.empty(), note);
		}
	}

	const testGroup GROUP("mcp", {{"files renamed in place", renamedInPlace}, {"a file put back", putBack},
		{"a file taken again", takenAgain}, {"many files left", manyLeft, company::none},
		{"a pair with one folder gone", pairWithOneGone}, {"a pair with one archive gone", archivesWithOneGone},
		{"parts of files one by one", partsOneByOne}, {"searches one by one", searchesOneByOne},
		{"loops with no list of their own", otherLoops}, {"requests made again", requestsAgain}});
}
