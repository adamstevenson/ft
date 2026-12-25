// What ft archive reads and writes: recorded modes, old and odd tars, archives inside archives, and archives made while
// another is made.
#include "editChecks.h"
#include "files.h"
#include "hash.h"
#include "testEnvironment.h"

#include <numeric>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

using namespace editChecks;

namespace {
	void recordedModes(testCase& test) {
		writeTar(test, "shut.tar", {file("shut", "secret\n", 0)});
		writeTar(test, "open.tar", {file("shut", "secret\n", 0644)});
		test.answers("a mode of 000 is listed as it is", test.ft({"archive", "list", "shut.tar"}), 0, "\n ---------- 000 ");
		extract(test, "shut.tar", "shut");
		test.same("and extracted as it is", modeOf(test, "shut/shut"), "0");
		test.answers("and differs from another", test.ft({"archive", "compare", "shut.tar", "open.tar"}), 0,
			"1 file whose mode alone changed");

		if(::getuid() == 0) return;
		::umask(022);
		writeTar(test, "wide.tar", {folder("all/", 0777), file("all/file", "x\n", 0666),
			hardLink("all/linked", "all/file", 0666)});
		extract(test, "wide.tar", "wide");
		test.same("extract keeps from a mode what the umask does",
			Strings{modeOf(test, "wide/all"), modeOf(test, "wide/all/file"), modeOf(test, "wide/all/linked")},
			Strings{"755", "644", "644"});
	}

	// A member's header with another size than its content has.
	std::string recordingSize(const testArchives::tarMember& member, int size) {
		constexpr std::size_t SIZE_AT = 124;
		constexpr std::size_t SUM_AT = 148;
		std::string header = testArchives::tarBlocks(member);
		header.replace(SIZE_AT, 11, text::format("%011o", static_cast<unsigned>(size)));
		header.replace(SUM_AT, 8, "        ");
		const unsigned sum = std::accumulate(header.begin(), header.end(), 0U,
			[](unsigned total, char byte) { return total + static_cast<unsigned char>(byte); });
		return header.replace(SUM_AT, 6, text::format("%06o", sum)).replace(SUM_AT + 6, 1, 1, '\0');
	}

	void oddTars(testCase& test) {
		writeTar(test, "twoNames.tar", {file("d/t", "x\n"), softLink("d/b", "t"), hardLink("d/a", "d/b")});
		test.answers("a hard link to a symlink is a symlink", extract(test, "twoNames.tar", "twoNames"), 0,
			": 1 file, 2 links, 2 bytes; done");
		test.same("to the same place", files::linkTarget("twoNames/d/a").value_or("no link"), "t");
		writeTar(test, "climbing.tar", {softLink("d/b", "../t"), hardLink("a", "d/b")});
		test.answers("which must stay inside from where it is", extract(test, "climbing.tar", "climbing"), 1,
			"a (a link to ../t, outside climbing)");

		test.write("sized.tar", testArchives::tarBlocks(file("a", "hello\n")) + recordingSize(hardLink("b", "a", 0644), 6)
			+ testArchives::tarBlocks(file("c", "c\n")) + testArchives::tarEnd());
		test.answers("no content follows a hard link that records a size", test.ft({"archive", "list", "sized.tar"}), 0,
			"sized.tar holds 3 files, 8 bytes");
		test.write("dated", "d\n");
		programAnswer::of({"tar", "--format=gnu", "-g", "dates", "-cf", "dated.tar", "dated"});
		test.answers("the times GNU tar records in a header are no part of the name",
			test.ft({"archive", "list", "dated.tar"}), 0, "top level: dated (2 bytes)");
		writeTar(test, "typeless.tar", {file("d/", ""), {.name = "e/", .kind = '\0', .mode = 0755}, file("d/f", "f\n")});
		test.answers("a file whose name ends in a slash is a folder", extract(test, "typeless.tar", "typeless"), 0,
			": 1 file, 2 folders, 2 bytes; done");
	}

	// A zip is read from a file, so one inside a tar is unpacked into a temporary file first.
	void nestedArchive(testCase& test) {
		test.write("content.txt", "content\n");
		test.ft({"archive", "create", "inner.zip", "content.txt"});
		test.ft({"archive", "create", "middle.tar", "inner.zip"});
		test.ft({"archive", "create", "outer.tar", "middle.tar"});
		test.makeFolder("temporary");
		test.answers("a zip in a tar in a tar is listed",
			test.ft({"archive", "--member", "middle.tar/inner.zip", "list", "outer.tar"},
				{.environment = testEnvironment::with({{"TMPDIR", test.pathOf("temporary")}})}), 0, "content.txt");
		test.same("and leaves no temporary file", files::names("temporary").value_or(Strings{"no folder"}), Strings{});
	}

	// Whichever is last, the archive is whole.
	void createdAtOnce(testCase& test) {
		for(const std::string& side : Strings{"left", "right"}) {
			for(int number = 0; number < 40; number++) test.write(side + "/" + std::to_string(number), hash::randomHex(20000));
		}
		int damaged = 0;
		for(int round = 0; round < 15; round++) {
			startedProgram left({builtPrograms::path("ft"), "archive", "--force", "create", "both.tgz", "left"});
			startedProgram right({builtPrograms::path("ft"), "archive", "--force", "create", "both.tgz", "right"});
			left.ending();
			right.ending();
			if(test.ft({"archive", "list", "both.tgz"}).exit != 0) damaged++;
		}
		test.same("two creates of one archive never mix", damaged, 0);
	}

	void createdArchive(testCase& test) {
		::umask(022);
		test.write("packed/file", "file\n");
		test.write("precious", "precious\n");
		test.makeLink("precious", ".planted.tar.ft-partial");
		test.ft({"archive", "create", "planted.tar", "packed"});
		test.same("create writes through no link beside the archive", test.read("precious"), "precious\n");
		test.same("and makes the archive as any new file", modeOf(test, "planted.tar"), "644");
		test.write("planted.zip", "");
		for(const std::string& archive : Strings{"planted.tar", "planted.zip"}) {
			files::setMode(archive, 0600);
			test.answers(archive + " is replaced", test.ft({"archive", "--force", "create", archive, "packed"}), 0, "created");
			test.same("and stays as private as it was", modeOf(test, archive), "600");
		}
		test.write("a:b/content.txt", "content\n");
		test.answers("a colon in a folder name is no remote host",
			test.ft({"archive", "create", "a:b/packed.tar", "a:b/content.txt"}), 0, "created");
	}

	// A path of a socket has little room, so the name is one in the current folder.
	void listenAt(testCase& test, const std::string& name) {
		struct sockaddr_un address = {};
		address.sun_family = AF_UNIX;
		name.copy(address.sun_path, sizeof(address.sun_path) - 1);
		const int listener = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
		const bool isBound = ::bind(listener, reinterpret_cast<const struct sockaddr*>(&address), sizeof(address)) == 0;
		if(!isBound) test.stop("cannot make the socket " + name);
	}

	void packedSockets(testCase& test) {
		test.write("packed/file", "file\n");
		listenAt(test, "packed/socket");
		for(const std::string& archive : Strings{"sockets.tar", "sockets.zip"}) {
			const programAnswer answer = test.ft({"archive", "create", archive, "packed"});
			test.answers("a socket is not counted in " + archive, answer, 0, ": 1 file, 1 folder, 5 bytes");
			test.answers("and is said to be left out", answer, 0,
				"left out 1 socket, which no archive holds: " + test.pathOf("packed/socket"));
		}
		test.answers("a socket alone makes no archive", test.ft({"archive", "create", "one.tar", "packed/socket"}), 1,
			"it is a socket, which no archive holds");
	}

	const testGroup GROUP("edit", {{"modes an archive records", recordedModes}, {"old and odd tars", oddTars},
		{"a zip in a tar in a tar", nestedArchive}, {"two archives made at once", createdAtOnce},
		{"an archive made anew", createdArchive}, {"sockets in an archive", packedSockets}});
}
