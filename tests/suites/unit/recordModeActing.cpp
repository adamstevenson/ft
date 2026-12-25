// --records of the commands that act or ask the machine: ps, kill, port, mkdir, cp, mv and http.
#include "fakeServers.h"
#include "files.h"
#include "listeningPorts.h"
#include "process.h"
#include "recordMode.h"
#include "regex.h"

#include <unistd.h>

namespace {
	void processes(testCase& test) {
		const std::string marker = "ft-records-ps-" + std::to_string(::getpid());
		startedProgram sleeping = startedProgram::sleeper({marker});
		const recordedCall ps = recordedCall::of(test, {"ps", "--pattern", marker});
		test.check("ps --records: data is pid, parent, state, age, cpu, memory, start and the whole command line, "
			"no heading or count", regex::matches("~^" + sleeping.pidText()
				+ "\\t\\d+\\t\\w\\t\\d+\\t\\d+\\t\\d+\\t[\\dT:Z-]+\\t/bin/sh -c sleep 60; exit " + marker + "\\n$~", ps.data)
			&& text::contains(ps.output, "PID"), ps.printed);
		const recordedCall planned = recordedCall::of(test, {"kill", "--dry", "--pattern", marker});
		test.check("kill --records --dry: data is pid TAB what would happen",
			planned.data == sleeping.pidText() + "\twould be sent TERM\n", planned.printed);
		const recordedCall ended = recordedCall::of(test, {"kill", "--pattern", marker});
		test.check("kill --records: data is pid TAB outcome, the count line left out", ended.exit == 0
			&& regex::matches("~^" + sleeping.pidText() + "\\tended by TERM after [\\d.]+s\\n$~", ended.data)
			&& text::startsWith(ended.verdict, "ended 1 process"), ended.printed);
	}

	void ports(testCase& test) {
		const loopbackSocket listener;
		const std::string row = "~^tcp\\t" + regex::quoted(listener.place()) + "\\t" + std::to_string(::getpid()) + "\\t\\S*"
			+ regex::quoted(files::nameOf(process::ownPath())) + "~m";
		const recordedCall one = recordedCall::of(test, {"port", "--port", listener.portText()});
		test.check("port --records of one port: the sentence is shown, data is proto TAB address:port TAB pid TAB command",
			one.exit == 0 && regex::matches(row, one.data)
			&& text::startsWith(one.output, "port " + listener.portText() + ": listening on"), one.printed);
		const recordedCall every = recordedCall::of(test, {"port"});
		const std::string below = text::part(every.output, static_cast<long long>(every.output.find('\n')) + 1);
		test.check("port --records of every port: data has a row per socket holder, without the heading or count",
			text::startsWith(below, "PROTO") && regex::matches(row, every.data) && !text::contains(every.data, "PROTO")
			&& !text::contains(every.data, "listening sockets"), every.printed);
	}

	void moves(testCase& test) {
		test.write("moves/a.txt", "a\n");
		const std::string first = test.pathOf("moves/a.txt");
		const std::string second = test.pathOf("moves/b.txt");
		const recordedCall made = recordedCall::of(test, {"--relative-to", test.folder(), "mkdir",
			test.pathOf("moves/new/deep"), test.pathOf("moves")});
		test.check("mkdir --records: data is each folder, files their whole paths",
			made.output == "2 folders created for 2 paths; done, no need to check\ncreated moves/new/deep (2 new folders)\n"
				"moves already existed\n" && made.data == "moves/new/deep\nmoves\n"
			&& made.files == Strings{test.pathOf("moves/new/deep"), test.pathOf("moves")}, made.printed);
		const recordedCall copied = recordedCall::of(test, {"--relative-to", test.folder(), "cp", first, second});
		test.check("cp --records: data is the destination, files its whole path",
			copied.output == "copied moves/a.txt to moves/b.txt (1 file, 2 bytes); done, no need to check\n"
			&& copied.data == "moves/b.txt\n" && copied.files == Strings{second}, copied.printed);
		const recordedCall moved = recordedCall::of(test, {"--relative-to", test.folder(), "mv", first, second,
			test.pathOf("moves/new")});
		test.check("mv --records: data is each destination", text::startsWith(moved.output, "moved 2 paths into moves/new/")
			&& moved.data == "moves/new/a.txt\nmoves/new/b.txt\n"
			&& moved.files == Strings{test.pathOf("moves/new/a.txt"), test.pathOf("moves/new/b.txt")}, moved.printed);
	}

	void http(testCase& test) {
		const fakeServer server = fakeServer::web([](const webRequest&) -> webReply {
			return {.headers = {{"Content-Type", "text/plain"}}, .body = text::repeat("line\n", 3)};
		});
		test.check("records http test server starts", listeningPorts::takesConnections(server.portText()),
			"port " + server.portText());
		const recordedCall clipped = recordedCall::of(test, {"http", "--max-body", "7", server.url() + "/"});
		test.check("http --records: data is the body text shown, the status, headers and timing left out", clipped.exit == 0
			&& clipped.data == "line\nli\n" && text::contains(clipped.output, "200 OK")
			&& text::contains(clipped.output, "body:\nline\nli\nnote: 7 more bytes"), clipped.printed);
		test.check("http --records puts the clipping note in notes", clipped.notes.size() == 1
			&& text::contains(clipped.notes[0], "more bytes"), clipped.printed);
	}

	const testGroup GROUP("unit", {{"records of ps and kill", processes}, {"records of port", ports},
		{"records of mkdir, cp and mv", moves}, {"records of http", http}});
}
