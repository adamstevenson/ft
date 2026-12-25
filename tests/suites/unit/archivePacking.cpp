// ft archive: what it packs, lists and extracts, and the archives it refuses.
#include "archiveReader.h"
#include "files.h"
#include "hash.h"
#include "regex.h"
#include "tcpConnection.h"
#include "testArchives.h"
#include "testCase.h"
#include "testEnvironment.h"

#include <fcntl.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#include <zip.h>

namespace {
	void writeSource(testCase& test) {
		test.write("src/run.sh", "#!/bin/sh\necho hi\n", 0750);
		test.write("src/sub/n.txt", "note\n");
		test.makeLink("n.txt", "src/sub/n.link");
	}

	void checkExtraction(testCase& test, const std::string& kind) {
		const std::string archive = "pack." + kind;
		const std::string out = "out-" + kind;
		const programAnswer extracted = test.ft({"archive", "--to", out, "extract", archive});
		const auto script = files::status(out + "/src/run.sh");
		test.check("archive extract of a ." + kind + " writes files, modes and links, and says what it wrote",
			extracted.exit == 0 && test.read(out + "/src/sub/n.txt") == "note\n" && script && (script->st_mode & 0777) == 0750
			&& files::linkTarget(out + "/src/sub/n.link") == "n.txt"
			&& text::startsWith(extracted.output, "extracted " + archive + " into " + out
				+ ": 2 files, 1 link, 2 folders, 23 bytes; done, the files below are in place\n")
			&& extracted.says("\n  src/run.sh  18\n"), extracted.all());
		test.write(out + "/src/sub/n.txt", "changed\n");
		const programAnswer refused = test.ft({"archive", "--to", out, "extract", archive});
		test.check("archive extract of a ." + kind + " refuses to overwrite and names the files",
			refused.exit == 1 && refused.complains(out + "/src/sub/n.txt") && refused.complains("force")
			&& test.read(out + "/src/sub/n.txt") == "changed\n", refused.errors);
		const programAnswer forced = test.ft({"archive", "--force", "--to", out, "extract", archive});
		test.check("archive extract --force of a ." + kind + " replaces the files and says so",
			forced.exit == 0 && test.read(out + "/src/sub/n.txt") == "note\n" && forced.says("replaced 3 existing"),
			forced.all());
	}

	void checkKind(testCase& test, const std::string& kind) {
		writeSource(test);
		const std::string archive = "pack." + kind;
		const programAnswer created = test.ft({"archive", "create", archive, "src"});
		test.check("archive create makes a ." + kind + " and says what it packed",
			created.exit == 0 && files::isFile(archive) && text::startsWith(created.output, "created " + archive)
			&& created.says("2 files, 1 link, 2 folders, 23 bytes"), created.all());
		const programAnswer listed = test.ft({"archive", "list", archive});
		test.check("archive list of a ." + kind + " sums it up first, then lists each entry with its size",
			listed.exit == 0 && text::startsWith(listed.output, archive + " holds 2 files, 1 link, 2 folders, 23 bytes")
			&& listed.says("top level: src/ (23 bytes)") && regex::matches(R"(~ 18  src/run\.sh$~m)", listed.output)
			&& listed.says("src/sub/n.link -> n.txt"), listed.all());
		checkExtraction(test, kind);
	}

	void overwriting(testCase& test) {
		writeSource(test);
		test.ft({"archive", "create", "pack.zip", "src"});
		const programAnswer again = test.ft({"archive", "create", "pack.zip", "src"});
		test.answers("archive create refuses to overwrite an archive", again, 1, "already exists");
		const programAnswer forced = test.ft({"archive", "--force", "create", "pack.zip", "src/sub"});
		test.answers("archive create --force replaces it", forced, 0, "replaced");
		const programAnswer inside = test.ft({"archive", "create", "src/self.tar", "src"});
		test.check("archive create refuses an archive inside a folder it packs",
			inside.exit == 1 && inside.complains("inside") && !files::exists("src/self.tar"), inside.errors);
	}

	void namedPipe(testCase& test) {
		test.makeFolder("pipes");
		test.makePipe("pipes/queue", 0644);
		const programAnswer refused = test.ft({"archive", "create", "pipes.zip", "pipes"});
		test.check("archive create refuses a named pipe in a zip instead of waiting for a writer",
			refused.complains("it is a named pipe") && files::matching(".pipes*").empty(), refused.all());
	}

	std::string manySums() {
		std::string sums;
		for(int number = 0; number < 20000; number++) sums += hash::ofText(std::to_string(number), "md5") + "\n";
		return sums;
	}

	void damaged(testCase& test) {
		const std::string sums = manySums();
		test.write("sums.txt", sums);
		test.write("two.gz", testArchives::gzip("first\n") + testArchives::gzip("second\n"));
		const programAnswer both = test.ft({"archive", "--member", "two", "read", "two.gz"});
		test.check("archive reads every member of a .gz made of several", both.says("13 bytes, 2 lines"), both.all());
		const programAnswer packing = programAnswer::of({"tar", "-czf", "whole.tar.gz", "sums.txt"});
		if(packing.exit != 0) test.stop("tar cannot pack: " + packing.all());
		test.write("whole.gz", testArchives::gzip(sums));
		for(const std::string kind : {"gz", "tar.gz"}) {
			const std::string packed = test.read("whole." + kind);
			const auto half = static_cast<long long>(packed.size() / 2);
			test.write("cut-off." + kind, text::part(packed, 0, half));
			test.write("miscounted." + kind, text::part(packed, 0, -8) + std::string(4, '\0') + text::part(packed, -4));
			for(const std::string damage : {"cut-off", "miscounted"}) {
				const programAnswer listed = test.ft({"archive", "list", damage + "." + kind});
				test.check("archive list calls a " + damage + " ." + kind + " damaged", listed.complains("does not decompress"),
					listed.all());
			}
		}
	}

	void noArchive(testCase& test) {
		writeSource(test);
		const programAnswer unnamed = test.ft({"archive", "list", "src/run.sh"});
		test.check("archive refuses a name it cannot tell the format of", unnamed.exit == 1 && unnamed.complains(".zip"),
			unnamed.errors);
		test.write("junk.tar", text::repeat("x", 2048));
		const programAnswer junk = test.ft({"archive", "list", "junk.tar"});
		test.check("archive list refuses a file that is not a tar", junk.exit == 1 && junk.complains("not a tar archive"),
			junk.errors);
	}

	void hostile(testCase& test) {
		testArchives::writeZip("evil.zip", {{.name = "../evil.txt", .content = "x"}, {.name = "/abs.txt", .content = "x"},
			{.name = "ok.txt", .content = "ok"}});
		const programAnswer evil = test.ft({"archive", "--to", "evil-out", "extract", "evil.zip"});
		test.check("archive extract refuses .. and absolute entries, naming each, and writes nothing",
			evil.exit == 1 && evil.complains("../evil.txt") && evil.complains("/abs.txt") && !files::exists("evil-out/ok.txt")
			&& !files::exists("evil.txt"), evil.errors);

		testArchives::writeZip("links.zip", {{.name = "esc", .content = "/etc", .mode = S_IFLNK | 0777},
			{.name = "up", .content = "../../x", .mode = S_IFLNK | 0777}});
		const programAnswer links = test.ft({"archive", "--to", "links-out", "extract", "links.zip"});
		test.check("archive extract refuses links that point outside the target folder",
			links.exit == 1 && links.complains("esc") && links.complains("up") && !files::isLink("links-out/esc"), links.errors);

		test.write("through.tar", testArchives::tarBlocks({.name = "d", .kind = '2', .linkTarget = "sub"})
			+ testArchives::tarBlocks({.name = "d/x.txt", .content = "x\n"}) + testArchives::tarEnd());
		const programAnswer through = test.ft({"archive", "--to", "through-out", "extract", "through.tar"});
		test.check("archive extract refuses an entry that goes through a link the archive makes",
			through.exit == 1 && through.complains("d/x.txt") && !files::exists("through-out/d"), through.errors);

		test.write("climb.tar", testArchives::tarBlocks({.name = "a/../../climb.txt", .content = "x\n"})
			+ testArchives::tarBlocks({.name = "fine.txt", .content = "y\n"}) + testArchives::tarEnd());
		const programAnswer climb = test.ft({"archive", "--to", "climb-out", "extract", "climb.tar"});
		test.check("archive extract refuses a tar entry with a .. segment",
			climb.exit == 1 && climb.complains("climb.txt") && !files::exists("climb-out/fine.txt"), climb.errors);
	}

	// No command of ft shows what these two classes answer.
	void readersAndAddresses(testCase& test) {
		testArchives::writeZip("twins.zip", {{.name = "twinA", .content = "first"}, {.name = "twinB", .content = "second"}});
		test.write("twins.zip", text::replace("twinB", "twinA", test.read("twins.zip")));
		std::string contents;
		zipArchive::reader("twins.zip")->eachFile([&contents](const archiveEntry&, byteStream& content) {
			constexpr std::size_t CHUNK_BYTES = 8192;
			std::string chunk = content.read(CHUNK_BYTES);
			while(!chunk.empty()) {
				contents += chunk;
				chunk = content.read(CHUNK_BYTES);
			}
			contents += ' ';
		});
		test.same("two entries of a zip with the same name each give their own content", contents, "first second ");

		std::string held;
		for(const std::string address : {"127.0.0.1", "127.9.9.9", "::1", "0.0.0.0", "::", "203.0.113.9", "2001:db8::1"}) {
			held += std::to_string(static_cast<int>(localAddresses::holds(address)));
		}
		test.same("only loopback and interface addresses count as this machine's", held, "1110000");
	}

	// By the names in the zip; 0 for one that is not there.
	long long packedTime(const std::string& path, const std::string& name) {
		zip_t* archive = zip_open(path.c_str(), ZIP_RDONLY, nullptr);
		if(archive == nullptr) return 0;
		zip_stat_t status;
		zip_stat_init(&status);
		const bool isThere = zip_stat(archive, name.c_str(), 0, &status) == 0;
		zip_discard(archive);
		if(!isThere) return 0;
		return status.mtime;
	}

	void timesInZips(testCase& test) {
		constexpr long long LONG_AGO = 1000000000;
		test.write("packed/a.txt", "x");
		test.makeLink("a.txt", "packed/link");
		const struct timespec times[2] = {{LONG_AGO, 0}, {LONG_AGO, 0}};
		const bool isDated = ::utimensat(AT_FDCWD, "packed/link", times, AT_SYMLINK_NOFOLLOW) == 0;
		test.check("the link is dated", isDated);
		test.setTime("packed/a.txt", LONG_AGO);
		test.setTime("packed", LONG_AGO);
		test.answers("a zip is made", test.ft({"archive", "create", "a.zip", "packed"}), 0, "created a.zip");
		for(const std::string name : {"packed/", "packed/a.txt", "packed/link"}) {
			test.same("the zip has the time of " + name, packedTime("a.zip", name), LONG_AGO);
		}
	}

	// The link to the program of a process that has ended, and is not waited for yet, is there and leads nowhere.
	void linkThatCannotBeRead(testCase& test) {
		const pid_t ended = ::fork();
		if(ended == 0) ::_exit(0);
		if(ended < 0) test.stop("no process can be started");
		const std::string link = "/proc/" + std::to_string(ended) + "/exe";
		const bool hasEnded = waitFor([&]() { return !files::linkTarget(link); }, 3);
		const programAnswer packed = test.ft({"archive", "create", "a.zip", link});
		::waitpid(ended, nullptr, 0);
		if(!hasEnded) test.stop("the process did not end");
		test.answers("a link that cannot be read is not packed as one to nothing", packed, 1,
			"cannot read the link " + link);
	}

	void listings(testCase& test) {
		writeSource(test);
		test.ft({"archive", "create", "pack.tar", "src"});
		test.ft({"archive", "create", "pack.zip", "src/sub"});
		const programAnswer recorded = test.ft({"--records", "archive", "list", "pack.tar"});
		const std::string data = recorded.json()["data"].text();
		test.check("archive list --records hands on name TAB bytes rows, no summary",
			text::contains(data, "src/run.sh\t18\n") && !text::contains(data, "holds"), recorded.output);
		const programAnswer zip = test.ft({"archive", "list", "pack.zip"});
		const auto heading = regex::first("~^(  mode +compressed) method +size  name$~m", zip.output);
		test.check("archive list of a zip heads the compressed bytes as compressed, in line with them",
			heading && regex::matches("~^.{" + std::to_string((*heading)[1].size() - 1) + "}\\d stored ~m", zip.output),
			zip.output);
	}

	const testGroup GROUP("unit", {
		{"archive .zip", [](testCase& test) { checkKind(test, "zip"); }},
		{"archive .tar", [](testCase& test) { checkKind(test, "tar"); }},
		{"archive .tar.gz", [](testCase& test) { checkKind(test, "tar.gz"); }},
		{"archive over another", overwriting},
		{"archive of a named pipe", namedPipe},
		{"archive of a link that cannot be read", linkThatCannotBeRead},
		{"archive that is damaged", damaged},
		{"archive that is none", noArchive},
		{"archive with hostile entries", hostile},
		{"archive readers and own addresses", readersAndAddresses},
		{"times of folders and links in zips", timesInZips},
		{"archive listings", listings},
	});
}
