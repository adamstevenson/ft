// What an extraction leaves behind and says when it cannot go on, and what it finds out before it writes anything.
#include "archiveReader.h"
#include "atomicFile.h"
#include "editChecks.h"
#include "extractionFolders.h"
#include "fail.h"
#include "files.h"
#include "testEnvironment.h"

#include <fcntl.h>
#include <unistd.h>

using namespace editChecks;

namespace {
	// Takes long enough to unpack for a test to act in the meantime.
	constexpr std::size_t LONG_CONTENT = 64 * 1024 * 1024;
	constexpr int MOST_ATTEMPTS = 10;
	// Of a zip: where the flags and the name are in the header before a member and in its entry at the end.
	constexpr std::size_t FLAGS_BEFORE = 6;
	constexpr std::size_t NAME_BEFORE = 30;
	constexpr std::size_t FLAGS_AT_END = 8;
	constexpr std::size_t NAME_AT_END = 46;
	constexpr char ENCRYPTED = 1;

	struct meeting {
		std::string folder;
		int exit = -1;
		std::string errors = "";
		// Of private, while the extraction was still at work.
		std::string modeAtWork = "";
	};

	bool isMadeNew(const std::string& path) {
		const int descriptor = ::open(path.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0644);
		return descriptor >= 0 && ::close(descriptor) == 0;
	}

	// Extracts the archive and makes the file late as soon as the extraction writes, so after it has looked what is
	// there. An attempt in which the extraction was first with late says nothing, and is made again.
	meeting meetingAtLate(testCase& test, const std::string& archive, const std::string& to) {
		for(int attempt = 0; attempt < MOST_ATTEMPTS; attempt++) {
			meeting met = {.folder = to + std::to_string(attempt)};
			startedProgram extraction({builtPrograms::path("ft"), "archive", "--to", met.folder, "extract", archive},
				{.keepsErrors = true});
			const std::string closed = met.folder + "/private";
			if(!waitFor([&closed]() { return files::isFolder(closed); }, 60)) test.stop("nothing is extracted");
			met.modeAtWork = modeOf(test, closed);
			if(!isMadeNew(met.folder + "/late")) continue;
			test.append(met.folder + "/late", "mine\n");
			met.exit = extraction.ending().exit;
			met.errors = extraction.errors();
			return met;
		}
		test.stop("every extraction was faster than the test");
	}

	void filesThatAppear(testCase& test) {
		const std::vector<std::pair<std::string, testArchives::tarMember>> kinds = {{"file", file("late", "theirs\n")},
			{"hard link", hardLink("late", "first")}, {"link", softLink("late", "first")}};
		for(const auto& [words, late] : kinds) {
			std::string tar;
			for(const testArchives::tarMember& member : {folder("private/", 0700),
				file("long", std::string(LONG_CONTENT, '\0')), file("first", "first\n"), late}) {
				tar += testArchives::tarBlocks(member);
			}
			test.write("late.tar.gz", testArchives::gzip(tar + testArchives::tarEnd(), 1));
			const meeting met = meetingAtLate(test, "late.tar.gz", std::string("met") + late.kind);
			const std::string path = met.folder + "/late";
			test.check("a " + words + " does not replace a file that appeared since the check", met.exit == 1
				&& text::contains(met.errors, path + " appeared since the check"), met.errors);
			test.same("which stays as it is beside a " + words, test.read(path), "mine\n");
			test.check("and is no link", !files::isLink(path));
			test.same("a folder closed to others is so while the extraction is at work", met.modeAtWork, "700");
		}
	}

	void refusedPlaces(testCase& test) {
		test.write("source", "new\n");
		test.write("kept", "old\n");
		const filePlace kept("kept");
		const std::unique_ptr<byteStream> content = byteStream::ofText("new\n");
		const std::vector<std::pair<std::string, std::function<void()>>> ways = {
			{"copy", [&]() { atomicFile::copy("source", kept, 0644, standingFile::refused); }},
			{"stream", [&]() { atomicFile::fromStream(kept, *content, 0644, standingFile::refused); }},
			{"link", [&]() { atomicFile::link("source", kept, standingFile::refused); }}};
		for(const auto& [words, write] : ways) {
			const std::optional<ftError> refused = failureOf(write);
			test.check("a " + words + " that may replace nothing says what is there", refused
				&& text::contains(refused->message, "kept appeared since the check"));
			test.check("and leaves it, with no file of its own beside it, after a " + words, test.read("kept") == "old\n"
				&& files::matching(".ft-*").empty() && !files::isLink("kept"));
		}
		atomicFile::copy("source", kept, 0644);
		test.same("unless told so a copy replaces", test.read("kept"), "new\n");
	}

	void modesOfNewFolders(testCase& test) {
		::umask(022);
		test.makeFolder("top");
		extractionFolders folders("top", {{"a/b", 0700}, {"b", 0711}});
		folders.placeOf("a/b/c/file");
		folders.made("b");
		Strings modes;
		for(const std::string& name : Strings{"a", "a/b", "a/b/c", "b"}) modes.push_back(modeOf(test, "top/" + name));
		test.same("a folder is made with its mode, whichever entry asks for it", modes,
			Strings{"755", "700", "755", "711"});
		test.same("one that is missing is not made by a look", folders.entered("a/none"), "");
		test.check("which gives one that is there", text::endsWith(folders.entered("a/b"), "top/a/b"));
	}

	// The hard link stands before its file, which tar never writes.
	void linkBeforeItsFile(testCase& test) {
		writeTar(test, "early.tar", {hardLink("early", "run", 0755), file("run", "x\n", 0111)});
		test.answers("a hard link packed before its file is extracted", extract(test, "early.tar", "early"), 0,
			": 2 files, 4 bytes; done");
		test.same("and each has its own mode", modeOf(test, "early/early") + " " + modeOf(test, "early/run"), "755 111");
	}

	void unreadableSources(testCase& test) {
		if(::geteuid() == 0) return;
		writeTar(test, "run.tar", {file("run", "x\n", 0111), hardLink("again", "run", 0111)});
		test.answers("a hard link to a file its owner may not read is extracted", extract(test, "run.tar", "run"), 0,
			": 2 files, 4 bytes; done");
		test.same("both with the mode recorded", modeOf(test, "run/run") + " " + modeOf(test, "run/again"), "111 111");
	}

	void attributesAfterFailure(testCase& test) {
		if(::geteuid() == 0) return;
		test.write("half/closed", "x\n", 0200);
		writeTar(test, "half.tar", {folder("secret/", 0700), folder("secret/inside/", 0500), folder("shared/", 0750),
			file("run", "x\n", 0111), hardLink("again", "run", 0111), hardLink("bad", "closed")});
		test.answers("a failure is told with its reason", extract(test, "half.tar", "half"), 1,
			"cannot copy to half/bad: Permission denied; stopped with 2 files, 3 folders, 4 bytes written into half");
		Strings modes;
		for(const std::string& name : Strings{"secret", "secret/inside", "shared", "run", "again"}) {
			modes.push_back(modeOf(test, "half/" + name));
		}
		test.same("and what is written has the modes recorded", modes, Strings{"700", "500", "750", "111", "111"});
	}

	// The bit that says so is enough: nothing reads the content.
	void markEncrypted(testCase& test, const std::string& zip, const std::string& name) {
		std::string bytes = test.read(zip);
		const std::size_t before = bytes.find(name);
		const std::size_t atEnd = bytes.rfind(name);
		if(before == text::npos || before == atEnd) test.stop("no member " + name + " in " + zip);
		bytes[before - NAME_BEFORE + FLAGS_BEFORE] |= ENCRYPTED;
		bytes[atEnd - NAME_AT_END + FLAGS_AT_END] |= ENCRYPTED;
		test.write(zip, bytes);
	}

	void encryptedMembers(testCase& test) {
		const bool isPacked = testArchives::writeZip(test.pathOf("locked.zip"),
			{{.name = "one", .content = "first\n", .isStored = true},
				{.name = "secret", .content = "a header, then the bytes\n", .isStored = true}});
		if(!isPacked) test.stop("cannot write locked.zip");
		markEncrypted(test, "locked.zip", "secret");
		test.answers("list says which member is encrypted", test.ft({"archive", "list", "locked.zip"}), 0,
			"stored, encrypted");
		test.answers("a zip with an encrypted member is refused", extract(test, "locked.zip", "locked"), 1,
			"locked.zip holds 1 encrypted file, which ft cannot decrypt, so nothing was extracted: secret");
		test.check("before anything is written", !files::exists("locked"));
	}

	// Gives other files when it is read again.
	class changedArchive : public archiveReader {
	public:
		changedArchive(const archiveEntries& before, const archiveEntries& after) : before(before), after(after) {}

		archiveEntries entries() override { return before; }

		void eachFile(const visitor& visit) override {
			for(const archiveEntry& entry : after) {
				const std::unique_ptr<byteStream> content = byteStream::ofText("");
				visit(entry, *content);
			}
		}

	private:
		archiveEntries before;
		archiveEntries after;
	};

	archiveEntry entryOf(const std::string& name, long long size) {
		return archiveEntry::make(name, archiveEntry::kind::file, size, archiveEntry::NO_MODE, 0, "");
	}

	void changedArchives(testCase& test) {
		const archiveEntries known = {entryOf("a", 1), entryOf("b", 2)};
		struct change {
			std::string words;
			archiveEntries after;
			std::size_t visited;
		};
		const std::vector<change> changes = {{"another name", {entryOf("a", 1), entryOf("c", 2)}, 1},
			{"another size", {entryOf("a", 1), entryOf("b", 3)}, 1}, {"a file less", {entryOf("a", 1)}, 1},
			{"a file more", {entryOf("a", 1), entryOf("b", 2), entryOf("c", 3)}, 2}};
		for(const auto& [words, after, visited] : changes) {
			std::size_t seen = 0;
			changedArchive archive(known, after);
			const std::optional<ftError> refused = failureOf([&]() {
				archive.eachFileOf(archive.entries(), [&seen](std::size_t, byteStream&) { seen++; });
			});
			test.check("an archive that has " + words + " when it is read again has changed",
				refused && refused->message == "the archive changed while it was read");
			test.check("and nothing is taken for a file it is not, with " + words, seen == visited,
				std::to_string(seen));
		}
		std::size_t seen = 0;
		changedArchive same(known, known);
		same.eachFileOf(same.entries(), [&seen](std::size_t index, byteStream&) { seen += index + 1; });
		test.check("one that stays as it is gives each file by its index", seen == 3, std::to_string(seen));
	}

	void namesPastTheLimit(testCase& test) {
		writeTar(test, "many.tar", {folder("d/"), file("d/a", "a\n"), file("d/b", "b\n"), file("d/c", "c\n")});
		const programAnswer extracted = test.ft({"archive", "--limit", "1", "--to", "many", "extract", "many.tar"});
		test.answers("extract says how to see every name", extracted, 0,
			"2 more written; action=\"list\" with limit=4 shows every name");
		const programAnswer listed = test.ft({"archive", "--limit", "4", "list", "many.tar"});
		test.check("and that call does", listed.exit == 0 && listed.says("d/c") && listed.notes().empty(), listed.all());
	}

	void replacedBeforeStopping(testCase& test) {
		const bool isPacked = testArchives::writeZip(test.pathOf("damaged.zip"),
			{{.name = "new", .content = "new\n", .isStored = true}, {.name = "one", .content = "first\n", .isStored = true},
				{.name = "two", .content = "second\n", .isStored = true}});
		if(!isPacked) test.stop("cannot write damaged.zip");
		test.write("damaged.zip", text::replace("second\n", "sec0nd\n", test.read("damaged.zip")));
		test.write("there/one", "old\n");
		test.write("there/two", "old\n");
		const programAnswer stopped = test.ft({"archive", "--force", "--to", "there", "extract", "damaged.zip"});
		test.answers("a forced extraction that stops names the files it replaced already", stopped, 1,
			"written into there; 1 existing file is replaced already: there/one\n");
		test.same("and the one it came to last is whole", test.read("there/one") + test.read("there/two"),
			"first\nold\n");
	}

	const testGroup GROUP("edit", {{"files that appear during an extraction", filesThatAppear},
		{"places where nothing is replaced", refusedPlaces}, {"modes of new folders", modesOfNewFolders},
		{"hard links to files that may not be read", unreadableSources},
		{"a hard link before its file", linkBeforeItsFile},
		{"modes after an extraction that failed", attributesAfterFailure},
		{"encrypted members of a zip", encryptedMembers}, {"an archive that changes while it is read", changedArchives},
		{"names past the limit of extract", namesPastTheLimit},
		{"files replaced before an extraction stopped", replacedBeforeStopping}});
}
