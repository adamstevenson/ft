// Where ft archive create puts what it packs, under which names, and what it says when it cannot.
#include "editChecks.h"
#include "files.h"
#include "hash.h"
#include "testEnvironment.h"

#include <cstdlib>

using namespace editChecks;

namespace {
	const std::string QUOTED_NAME = "a\\056h";

	// A tar that comes first on the PATH and runs these lines of sh before the real one, if they let it.
	programOptions withTarAfter(testCase& test, const std::string& lines) {
		test.write("bin/tar", "#!/bin/sh\n" + lines + "PATH=${PATH#*:}\nexec tar \"$@\"\n", 0755);
		const char* path = std::getenv("PATH");
		if(path == nullptr) test.stop("there is no PATH");
		return {.environment = testEnvironment::with({{"PATH", test.pathOf("bin") + ":" + path}})};
	}

	void throughLink(testCase& test) {
		test.write("packed/file", "new\n");
		for(const std::string& kind : Strings{"tar", "tar.gz", "zip"}) {
			const std::string real = "real/store-" + kind;
			const std::string link = "latest." + kind;
			test.write(real, "old\n", 0600);
			test.makeLink("hop-" + kind, link);
			test.makeLink(real, "hop-" + kind);
			test.answers("create leaves the archive a link leads to without force: ." + kind,
				test.ft({"archive", "create", link, "packed"}), 1, link + " already exists; pass force to replace it");
			test.same("as it was", test.read(real), "old\n");
			test.answers("and replaces it with force, in the format of the name given",
				test.ft({"archive", "--force", "create", link, "packed"}), 0, "replaced the archive that was there");
			test.check("the links stay", files::isLink(link) && files::isLink("hop-" + kind));
			test.check("the archive itself is the new one", !files::isLink(real) && test.read(real) != "old\n");
			test.same("with the mode it had", modeOf(test, real), "600");
			test.answers("it can be read through the link", test.ft({"archive", "list", link}), 0, "1 file, 1 folder, 4 bytes");
			test.same("nothing else is left beside it", files::names("real").value_or(Strings{}).size(), std::size_t{1});
			files::removeFile(real);
		}
	}

	void linkWithoutFile(testCase& test) {
		test.write("file", "x\n");
		test.makeLink("gone.tar", "broken.tar");
		test.makeLink("loop.tar", "loop.tar");
		test.makeFolder("folder");
		test.makeLink("folder", "folder.tar");
		test.makePipe("pipe");
		test.makeLink("pipe", "pipe.tar");
		for(const Strings& options : {Strings{"archive"}, Strings{"archive", "--force"}}) {
			const auto created = [&](const std::string& archive) {
				Strings command = options;
				command.insert(command.end(), {"create", archive, "file"});
				return test.ft(command);
			};
			test.answers("a link that leads nowhere is refused", created("broken.tar"), 1,
				"broken.tar is a broken symlink to gone.tar; nothing was written");
			test.answers("so is one that leads to itself", created("loop.tar"), 1, "loop.tar is a symlink loop");
			test.answers("one to a folder", created("folder.tar"), 1, "which is a folder, not a file; nothing was written");
			test.answers("and one to a pipe", created("pipe.tar"), 1, "which is a named pipe, not a file; nothing was written");
		}
		test.check("the links stay as they are", files::linkTarget("broken.tar") == "gone.tar" && files::isLink("loop.tar")
			&& files::isLink("folder.tar") && files::isLink("pipe.tar") && !files::exists("gone.tar"));
	}

	void ownPlaceBehindLink(testCase& test) {
		test.write("packed/real.tar", "old\n");
		test.makeLink("packed/real.tar", "latest.tar");
		test.answers("an archive is not packed into itself through a link",
			test.ft({"archive", "--force", "create", "latest.tar", "packed/real.tar"}), 1, "latest.tar cannot pack itself");
		const programAnswer inside = test.ft({"archive", "--force", "create", "latest.tar", "packed"});
		test.answers("nor with the folder the link leads into", inside, 1,
			"packed/real.tar would be inside " + test.pathOf("packed") + ", which it packs");
		test.same("and stays as it was", test.read("packed/real.tar"), "old\n");
	}

	void madeMeanwhile(testCase& test) {
		test.write("file", "x\n");
		for(const std::string& archive : Strings{"a.tar", "a.tar.gz"}) {
			const programOptions meeting = withTarAfter(test, "echo theirs > '" + test.pathOf(archive) + "'\n");
			test.answers("an archive another program makes during the packing is not replaced: " + archive,
				test.ft({"archive", "create", archive, "file"}, meeting), 1,
				archive + " was made by another program meanwhile; nothing was written");
			test.same("and is still theirs", test.read(archive), "theirs\n");
			test.answers("with force it is", test.ft({"archive", "--force", "create", archive, "file"}, meeting), 0,
				"created " + archive);
			test.answers("and holds what was packed", test.ft({"archive", "list", archive}), 0, "1 file, 2 bytes");
		}
		test.check("no temporary file is left", files::matching(".ft-*").empty());
	}

	void namesWithBackslashes(testCase& test) {
		test.write(QUOTED_NAME, "right\n");
		test.write("a.h", "wrong\n");
		test.write("in\\056side/plain", "right\n");
		test.write("in.side/plain", "wrong\n");
		for(const std::string& kind : Strings{"tar", "tar.gz"}) {
			const std::string archive = "names." + kind;
			const std::string out = "out-" + kind;
			test.answers("a name with a backslash is packed into a ." + kind,
				test.ft({"archive", "create", archive, QUOTED_NAME, "in\\056side/plain"}), 0, "2 files, 12 bytes");
			extract(test, archive, out);
			test.same("as the file of that name", test.read(out + "/" + QUOTED_NAME), "right\n");
			test.same("from the folder of that name", test.read(out + "/plain"), "right\n");
			test.check("and not as the one it could stand for", !files::exists(out + "/a.h"));
		}
	}

	// Only GNU tar knows the option.
	void otherTar(testCase& test) {
		test.write(QUOTED_NAME, "x\n");
		const programOptions other = withTarAfter(test, "echo \"$*\" >> '" + test.pathOf("calls") + "'\n"
			"case \"$1\" in --version) echo 'bsdtar 3.7.4 - libarchive 3.7.4'; exit 0;; esac\n: > \"$3\"\nexit 0\n");
		test.answers("another tar packs the name too", test.ft({"archive", "create", "other.tar", QUOTED_NAME}, other), 0,
			"created other.tar");
		const std::string calls = test.read("calls");
		test.check("and is given no option of GNU tar", text::contains(calls, "-c -f") && !text::contains(calls, "unquote"),
			calls);
	}

	void failedCompression(testCase& test) {
		test.write("random", hash::randomHex(300000));
		const std::string limited = "trap '' XFSZ; ulimit -f 40; exec \"$0\" archive create \"$1\" random";
		for(const std::string& archive : Strings{"full.gz", "full.tar.gz"}) {
			const programAnswer full = programAnswer::of({"/bin/sh", "-c", limited, builtPrograms::path("ft"), archive});
			test.answers("a compression that cannot be written names the archive", full, 1,
				"cannot write " + archive + ": File too large");
			test.check("and leaves nothing", !files::exists(archive) && files::matching(".ft-*").empty(), full.all());
		}
	}

	// The first bytes of a process's memory belong to nothing, so the file opens and gives an error.
	void failedReading(testCase& test) {
		if(!files::isReadable("/proc/self/mem")) return;
		const programAnswer unread = test.ft({"archive", "create", "memory.gz", "/proc/self/mem"});
		test.check("a source that cannot be read is named, and not the archive", unread.exit == 1
			&& unread.complains("cannot read /proc/") && unread.complains("/mem: Input/output error")
			&& !unread.complains("cannot write"), unread.all());
		test.check("and no archive is made", !files::exists("memory.gz") && files::matching(".ft-*").empty());
	}

	const testGroup GROUP("edit", {{"an archive behind a link", throughLink},
		{"an archive's link that leads to no file", linkWithoutFile},
		{"an archive packed into itself through a link", ownPlaceBehindLink},
		{"an archive made by another meanwhile", madeMeanwhile},
		{"backslashes in names packed", namesWithBackslashes}, {"a tar that is not GNU's", otherTar},
		{"a compression that cannot be written", failedCompression},
		{"a file to compress that cannot be read", failedReading}});
}
