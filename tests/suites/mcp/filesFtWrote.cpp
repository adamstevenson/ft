// The notes that say a file may still be written: none on a file whose last writer was ft itself, whatever its name, its
// spelling or the tool that wrote it, and one on the very file that was read, however the call named it.
#include "fakeServers.h"
#include "mcpCalls.h"
#include "wallClock.h"

#include <algorithm>
#include <fcntl.h>
#include <iostream>
#include <unistd.h>

namespace {
	using mcpCalls::basedTools;
	using mcpCalls::step;

	const std::string BEING_WRITTEN = "may still be written";
	const std::string END_READ_AGAIN = "this file's end was read";

	// What another program does. It sets the time of its change ahead, so that the change is a recent one also to a read
	// that comes late on a busy machine.
	void appendElsewhere(testCase& test, const std::string& name) {
		test.append(name, "one more line\n");
		test.setTime(name, wallClock::now() + 30);
	}

	// A server in the folder above the test's own, whose calls have the test's folder as their base.
	class session {
	public:
		explicit session(const testCase& test) : base(test.folder()), server(basedTools(test).options()) {}

		mcpClient::reply call(const std::string& tool, const Json::Object& arguments) {
			return server.call(tool, withBase(arguments));
		}
		mcpClient::reply show(const std::string& file) {
			return call("ft_show", {{"file", file}});
		}
		Strings liveNotes(const std::string& tool, const Json::Object& arguments) {
			return server.notesOf(tool, withBase(arguments), BEING_WRITTEN);
		}
		double secondsOf(const std::string& tool, const Json::Object& arguments) {
			return server.measured(tool, withBase(arguments)).second;
		}

	private:
		std::string base;
		mcpClient server;

		Json withBase(const Json::Object& arguments) const {
			return Json::object({{"base", base}}).with(Json(arguments));
		}
	};

	// The file is read, written by this call of ft and read again: the second read earns neither note.
	void readBack(testCase& test, const std::string& label, const std::string& file, const std::string& tool,
		const Json::Object& arguments) {
		session calls(test);
		calls.show(file);
		const std::string before = test.read(file);
		const mcpClient::reply writing = calls.call(tool, arguments);
		test.check(label + ": ft writes the file", !writing.isError && test.read(file) != before, writing.text);
		const mcpClient::reply again = calls.show(file);
		test.check(label + ": a read after ft's own write earns no note", !again.isError && !again.says(BEING_WRITTEN)
			&& !again.says(END_READ_AGAIN), again.text);
		appendElsewhere(test, file);
		const mcpClient::reply later = calls.show(file);
		test.check(label + ": but one after another program's write does", later.says(BEING_WRITTEN), later.text);
	}

	Json::Object batchOf(const std::string& file) {
		const Json edit = Json::object({{"op", "replace"}, {"anchor", "one"}, {"with", "one and a half"}});
		return {{file, Json::list({edit})}};
	}

	void namesWithBrackets(testCase& test) {
		test.write("app/[id]/page.tsx", "one\ntwo\n");
		readBack(test, "a file in a folder [id]", "app/[id]/page.tsx", "ft_batch", batchOf("app/[id]/page.tsx"));
	}

	void spellingsOfOneFile(testCase& test) {
		test.write("src/a.cpp", "one\ntwo\n");
		readBack(test, "an edit of ./src/a.cpp", "src/a.cpp", "ft_batch", batchOf("./src/a.cpp"));
		test.write("app.log", "first\n");
		test.makeLink("app.log", "current.log");
		session calls(test);
		calls.show("./app.log");
		appendElsewhere(test, "app.log");
		const Json::Object linked = {{"file", "current.log"}};
		const Strings notes = calls.liveNotes("ft_show", linked);
		test.check("a file that grew since it was read by another name is noted under the name given now",
			notes.size() == 1 && text::startsWith(notes[0], test.pathOf("current.log") + " changed"),
			text::join("\n", notes));
		appendElsewhere(test, "app.log");
		const Strings both = calls.liveNotes("ft_grep",
			{{"pattern", "first"}, {"files", Json::list({"app.log", "./app.log"})}});
		test.check("and once when one call names it twice",
			both.size() == 1 && text::startsWith(both[0], test.pathOf("app.log") + " changed"), text::join("\n", both));
	}

	const std::string LATIN = "caf\xE9\n";
	const std::string DOS = "one\r\ntwo\r\n";

	void convertedFiles(testCase& test) {
		test.write("latin.txt", LATIN);
		readBack(test, "ft_encoding to_utf8", "latin.txt", "ft_encoding",
			{{"files", Json::list({"latin.txt"})}, {"to_utf8", true}, {"from", "latin1"}});
		test.write("dos.txt", DOS);
		readBack(test, "ft_encoding to_lf", "dos.txt", "ft_encoding", {{"files", Json::list({"dos.txt"})}, {"to_lf", true}});
		test.write("globbed/dos.txt", DOS);
		readBack(test, "ft_encoding of a glob", "globbed/dos.txt", "ft_encoding",
			{{"files", Json::list({"globbed/*.txt"})}, {"to_lf", true}});
		test.write("folder/sub/dos.txt", DOS);
		readBack(test, "ft_encoding of a folder", "folder/sub/dos.txt", "ft_encoding",
			{{"files", Json::list({"folder"})}, {"to_lf", true}});
		test.write("piped.txt", DOS);
		readBack(test, "ft_encoding as a step of a pipe", "piped.txt", "ft_pipe",
			{{"steps", Json::list({step("encoding", {{"files", Json::list({"piped.txt"})}, {"to_lf", true}})})}});
	}

	// A report on a file's encoding writes nothing, so it hides no other writer.
	void checkedFiles(testCase& test) {
		test.write("app.log", "first\n");
		session calls(test);
		calls.show("app.log");
		test.append("app.log", "one more line\n");
		calls.call("ft_encoding", {{"files", Json::list({"app.log"})}});
		const mcpClient::reply again = calls.show("app.log");
		test.check("a report on a file's encoding is no write of ft", again.says(END_READ_AGAIN), again.text);
	}

	void decodedFiles(testCase& test) {
		const Json::Object decoding = {{"text", "b25lIGFuZCB0d28="}, {"as", "base64"}, {"to", "decoded.txt"}, {"force", true}};
		test.write("decoded.txt", "one\n");
		readBack(test, "ft_decode to", "decoded.txt", "ft_decode", decoding);
		test.write("decoded.txt", "one\n");
		readBack(test, "ft_decode to as a step of a pipe", "decoded.txt", "ft_pipe",
			{{"steps", Json::list({step("decode", decoding)})}});
	}

	void savedPages(testCase& test) {
		const std::string pages = test.newFolder();
		test.write(pages + "/page.txt", "the page as it was served\n");
		const fakeServer daemon = fakeServer::ofFolder(pages);
		const Json::Object saving = {{"url", daemon.url() + "/page.txt"}, {"save", test.pathOf("page.txt")}, {"force", true}};
		test.write("page.txt", "old\n");
		readBack(test, "ft_http save", "page.txt", "ft_http", saving);
		test.write("page.txt", "old\n");
		readBack(test, "ft_http save as a step of a pipe", "page.txt", "ft_pipe",
			{{"steps", Json::list({step("http", saving)})}});
	}

	// Two files of one name: only that in the base of its own that the read names is read, and only it is noted.
	void basesOfReads(testCase& test) {
		test.write("app.log", "first\n");
		test.write("sub/app.log", "first\n");
		const Json read = Json::object({{"file", "app.log"}, {"base", test.pathOf("sub")}});
		const Json::Object reads = {{"reads", Json::list({read})}};
		const Json::Object piped = {{"steps", Json::list({step("show", reads)})}};
		session calls(test);
		calls.call("ft_show", reads);
		appendElsewhere(test, "sub/app.log");
		Strings notes = calls.liveNotes("ft_show", reads);
		test.check("a read with a base of its own is noted under that base",
			notes.size() == 1 && text::startsWith(notes[0], test.pathOf("sub/app.log") + " changed"),
			text::join("\n", notes));
		appendElsewhere(test, "sub/app.log");
		notes = calls.liveNotes("ft_pipe", piped);
		test.check("and so it is as a step of a pipe",
			notes.size() == 1 && text::startsWith(notes[0], test.pathOf("sub/app.log") + " changed"),
			text::join("\n", notes));
		calls.show("app.log");
		appendElsewhere(test, "app.log");
		notes = calls.liveNotes("ft_show", reads);
		test.check("the file of that name in the call's base, which was not read, is not noted", notes.empty(),
			text::join("\n", notes));
	}

	void globsOfReads(testCase& test) {
		for(const std::string name : {"a", "b", "[c]"}) test.write("logs/" + name + ".log", "first\n");
		const Json globs = Json::list({"logs/*.log"});
		const std::vector<mcpCalls::toolCall> reads = {
			{"ft_show", Json::object({{"file", "logs/*.log"}})},
			{"ft_show", Json::object({{"files", globs}})},
			{"ft_show", Json::object({{"reads", Json::list({Json::object({{"file", "*.log"}, {"base", test.pathOf("logs")}})})}})},
			{"ft_grep", Json::object({{"pattern", "first"}, {"files", globs}})},
		};
		session calls(test);
		calls.call(reads[0].tool, reads[0].arguments.fields());
		for(const mcpCalls::toolCall& read : reads) {
			appendElsewhere(test, "logs/b.log");
			const Strings notes = calls.liveNotes(read.tool, read.arguments.fields());
			test.check("of the files a glob matches the one that grew is noted: " + read.arguments.plain(),
				notes.size() == 1 && text::startsWith(notes[0], test.pathOf("logs/b.log") + " changed"),
				text::join("\n", notes));
		}
		appendElsewhere(test, "logs/[c].log");
		const Strings notes = calls.liveNotes("ft_show", {{"file", "logs/[c].log"}});
		test.check("a name with brackets that a file has is no glob",
			notes.size() == 1 && text::startsWith(notes[0], test.pathOf("logs/[c].log") + " changed"),
			text::join("\n", notes));
	}

	// Holds many descriptors, so that a look through all of them takes its time.
	startedProgram holderOfMany(const std::string& path) {
		constexpr int DESCRIPTORS = 900;
		startedProgram holder([path]() {
			for(int held = 0; held < DESCRIPTORS; held++) {
				if(::open(path.c_str(), O_RDONLY | O_CLOEXEC) < 0) return 1;
			}
			std::cout << "ready" << std::endl;
			::pause();
			return 0;
		}, {.isSpokenTo = true});
		return holder;
	}

	void manyRecentFiles(testCase& test) {
		constexpr int HOLDERS = 5;
		constexpr int FILES = 100;
		test.write("held.txt", "held\n");
		std::vector<startedProgram> holders;
		for(int number = 0; number < HOLDERS; number++) {
			holders.push_back(holderOfMany(test.pathOf("held.txt")));
			if(!holders.back().line()) test.stop("a program could not hold its descriptors");
		}
		Strings names;
		for(int number = 0; number < FILES; number++) {
			names.push_back("made" + std::to_string(number) + ".txt");
			test.write(names.back(), "first\n");
			test.setTime(names.back(), wallClock::now() + 300);
		}
		const auto searchOf = [](const Strings& files) -> Json::Object { return {{"pattern", "first"}, {"files", files}}; };
		session calls(test);
		const auto leastOf = [&](const Strings& files) {
			double least = calls.secondsOf("ft_grep", searchOf(files));
			for(int again = 0; again < 2; again++) least = std::min(least, calls.secondsOf("ft_grep", searchOf(files)));
			return least;
		};
		const double one = leastOf({names[0]});
		const double all = leastOf(names);
		test.check("a hundred files just made are looked up in one look through the processes, not in a hundred",
			all < 5 * one + 0.3, text::format("one file %.3fs, a hundred %.3fs", one, all));
		const int first = ::open(names[3].c_str(), O_WRONLY | O_APPEND | O_CLOEXEC);
		const int second = ::open(names[7].c_str(), O_WRONLY | O_APPEND | O_CLOEXEC);
		const Strings notes = calls.liveNotes("ft_grep", searchOf(names));
		::close(first);
		::close(second);
		test.check("and each that is open for writing is noted", notes.size() == 2
			&& text::startsWith(notes[0], test.pathOf(names[3])) && text::startsWith(notes[1], test.pathOf(names[7])),
			text::join("\n", notes));
	}

	const testGroup GROUP("mcp", {{"ft's writes under brackets", namesWithBrackets},
		{"one file spelled two ways", spellingsOfOneFile}, {"files ft converted", convertedFiles},
		{"files ft only checked", checkedFiles}, {"files ft decoded", decodedFiles}, {"pages ft saved", savedPages},
		{"growing files in bases of reads", basesOfReads}, {"growing files among globs", globsOfReads},
		{"writers of many files", manyRecentFiles, company::none}});
}
