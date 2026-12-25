// Archives made to do harm, and damaged ones: each is refused before anything is written.
#include "archiveSafety.h"
#include "extractionFolders.h"
#include "fail.h"
#include "files.h"
#include "testArchives.h"
#include "testCase.h"

#include <numeric>

namespace {
	constexpr std::size_t DEEP = 16;
	constexpr std::size_t CHECKSUM_OFFSET = 148;
	constexpr std::size_t CHECKSUM_LENGTH = 8;
	constexpr std::size_t SIZE_OFFSET = 124;
	constexpr std::size_t HEADER = 512;
	// What the system reads as "..", as a name ends at its first NUL.
	const std::string DISGUISED_CLIMB("..\0x", 4);

	using testArchives::tarBlocks;
	using testArchives::tarEnd;

	std::string repeated(const std::string& text, std::size_t times) {
		std::string all;
		for(std::size_t done = 0; done < times; done++) all += text;
		return all;
	}

	// So deep that extraction goes by the open folder, then up again to beside the folder extracted into.
	std::string climbingTo(const std::string& name) {
		return repeated("d/", DEEP) + repeated(DISGUISED_CLIMB + "/", DEEP + 1) + name;
	}

	// The header that gives the entry after it this field.
	std::string pax(const std::string& key, const std::string& value) {
		const std::string rest = " " + key + "=" + value + "\n";
		std::size_t length = rest.size();
		while(std::to_string(length).size() + rest.size() != length) {
			length = std::to_string(length).size() + rest.size();
		}
		return tarBlocks({.name = "pax", .content = std::to_string(length) + rest, .kind = 'x'});
	}

	// The member with other bytes in its size field, the checksum made to match.
	std::string withSizeField(const testArchives::tarMember& member, const std::string& field) {
		std::string blocks = tarBlocks(member);
		blocks.replace(SIZE_OFFSET, field.size(), field);
		blocks.replace(CHECKSUM_OFFSET, CHECKSUM_LENGTH, CHECKSUM_LENGTH, ' ');
		const unsigned sum = std::accumulate(blocks.begin(), blocks.begin() + HEADER, 0U,
			[](unsigned total, char byte) { return total + static_cast<unsigned char>(byte); });
		return blocks.replace(CHECKSUM_OFFSET, CHECKSUM_LENGTH, text::format("%06o", sum) + std::string("\0 ", 2));
	}

	// The archive is marked in a list, and extract refuses it and makes nothing.
	void checkRefused(testCase& test, const std::string& what, const std::string& archive, const std::string& reason) {
		const programAnswer listed = test.ft({"archive", "list", archive});
		test.check("archive list marks " + what, listed.exit == 0 && listed.says("\n!") && listed.says(reason),
			listed.all());
		const programAnswer extracted = test.ft({"archive", "--to", "out/in", "extract", archive});
		test.check("archive extract refuses " + what + " and writes nothing", extracted.exit == 1
			&& extracted.complains("nothing was extracted") && extracted.complains(reason) && !files::exists("out/in"),
			extracted.all());
	}

	void namesWithNul(testCase& test) {
		const std::string reason = "a NUL byte in its name";
		test.write("out/victim.txt", "kept\n");
		const std::string climbing = climbingTo("victim.txt");
		const testArchives::tarMember evil = {.name = "n", .content = "evil\n"};
		test.write("pax.tar", pax("path", climbing) + tarBlocks(evil) + tarEnd());
		checkRefused(test, "a pax path with a NUL byte", "pax.tar", reason);
		test.write("gnu.tar", tarBlocks({.name = "long", .content = climbing, .kind = 'L'}) + tarBlocks(evil)
			+ tarEnd());
		checkRefused(test, "a GNU long name with a NUL byte", "gnu.tar", reason);
		test.write("folder.tar", pax("path", climbingTo("")) + tarBlocks({.name = "n", .kind = '5', .mode = 0700})
			+ tarEnd());
		checkRefused(test, "a folder with a NUL byte in its name", "folder.tar", reason);
		test.check("no such archive changes a file beside the folder extracted into",
			test.read("out/victim.txt") == "kept\n", test.read("out/victim.txt"));
	}

	void targetsWithNul(testCase& test) {
		const std::string reason = "a target with a NUL byte";
		test.write("out/secret.txt", "secret\n");
		test.write("link.tar", pax("linkpath", DISGUISED_CLIMB) + tarBlocks({.name = "up", .kind = '2'}) + tarEnd());
		checkRefused(test, "a link target with a NUL byte", "link.tar", "a link to " + reason);
		test.write("hard.tar", pax("linkpath", climbingTo("secret.txt")) + tarBlocks({.name = "stolen", .kind = '1'})
			+ tarEnd());
		checkRefused(test, "a hard link target with a NUL byte", "hard.tar", "a hard link to " + reason);
		const bool isPacked = testArchives::writeZip(test.pathOf("link.zip"),
			{{.name = "up", .content = DISGUISED_CLIMB, .mode = S_IFLNK | 0777, .isStored = true}});
		if(!isPacked) test.stop("cannot write link.zip");
		checkRefused(test, "a link target with a NUL byte in a zip", "link.zip", "a link to " + reason);
	}

	// Whatever name got as far as this.
	void foldersEntered(testCase& test) {
		test.makeFolder("top");
		extractionFolders folders("top");
		for(const std::string& name : {std::string(".."), DISGUISED_CLIMB}) {
			const std::optional<ftError> refused = failureOf([&]() { folders.placeOf("a/" + name + "/x"); });
			test.check("no folder is entered by a name that leads up or ends early", refused
				&& text::contains(refused->message, "is no name of a folder"));
		}
	}

	void impossibleLinks(testCase& test) {
		const std::string file = tarBlocks({.name = "a", .content = "text\n"});
		test.write("empty.tar", file + tarBlocks({.name = "l", .kind = '2'}) + tarEnd());
		checkRefused(test, "a link without a target", "empty.tar", "a link to nothing");
		for(const char kind : {'1', '2'}) {
			test.write("top.tar", file + tarBlocks({.name = ".", .kind = kind, .linkTarget = "a"}) + tarEnd());
			checkRefused(test, "a link in the place of the top folder", "top.tar",
				"in place of the folder extracted into");
		}
		test.write("dot.tar", tarBlocks({.name = "./", .kind = '5'}) + file + tarEnd());
		const programAnswer whole = test.ft({"archive", "--to", "dot", "extract", "dot.tar"});
		test.check("an entry for the top folder itself is no reason to refuse", whole.exit == 0
			&& test.read("dot/a") == "text\n", whole.all());
	}

	// A stored link of a zip whose bytes are not those of its checksum.
	void damagedLink(testCase& test) {
		const bool isPacked = testArchives::writeZip(test.pathOf("sound.zip"), {{.name = "a", .content = "text\n"},
			{.name = "l", .content = "sub/target", .mode = S_IFLNK | 0777, .isStored = true}});
		if(!isPacked) test.stop("cannot write sound.zip");
		test.write("damaged.zip", text::replace("sub/target", "sub/targex", test.read("sound.zip")));
		const programAnswer extracted = test.ft({"archive", "--to", "out", "extract", "damaged.zip"});
		test.check("archive extract refuses a zip with a damaged link and writes nothing", extracted.exit == 1
			&& extracted.complains("nothing was extracted") && !files::exists("out"), extracted.all());

		archiveEntry entry = archiveEntry::make("l", archiveEntry::kind::link, 0, archiveEntry::NO_MODE, 0, "");
		entry.targetProblem = "CRC error";
		const std::string reason = archiveSafety({entry}).reason(entry, "outside");
		test.check("a link that cannot be read is refused with the reason", reason
			== "a link whose target cannot be read: CRC error", reason);
	}

	void sizes(testCase& test) {
		const std::string file = tarBlocks({.name = "a", .content = "text\n"});
		const testArchives::tarMember second = {.name = "b"};
		const std::string tooLarge = "\x81" + std::string(11, '\0');
		const std::vector<std::pair<std::string, std::string>> archives = {
			{"letters", file + withSizeField(second, "garbage!!!!")},
			{"a negative number", file + withSizeField(second, std::string(12, '\xff'))},
			{"a number too large", file + withSizeField(second, tooLarge)},
			{"a negative pax size", file + pax("size", "-5") + tarBlocks(second)},
			{"a pax size too large", file + pax("size", "99999999999999999999") + tarBlocks(second)},
			{"a pax size of letters", file + pax("size", "12x") + tarBlocks(second)},
			{"a long name of a negative size",
				file + withSizeField({.name = "b", .kind = 'L'}, std::string(12, '\xff')) + tarBlocks(second)},
		};
		for(const auto& [size, content] : archives) {
			test.write("sizes.tar", content + tarEnd());
			const programAnswer extracted = test.ft({"archive", "--to", "out", "extract", "sizes.tar"});
			test.check("a tar with " + size + " for a size is damaged, and nothing is extracted", extracted.exit == 1
				&& extracted.complains("sizes.tar is damaged: the size of b is not valid") && !files::exists("out"),
				extracted.all());
		}
	}

	void unusualSizes(testCase& test) {
		const std::string fiveBytes = "\x80" + std::string(10, '\0') + "\x05";
		test.write("odd.tar", withSizeField({.name = "blank"}, std::string(12, ' '))
			+ withSizeField({.name = "binary", .content = "text\n"}, fiveBytes)
			+ withSizeField({.name = "hard", .kind = '1', .linkTarget = "binary"}, "garbage!!!!") + tarEnd());
		const programAnswer extracted = test.ft({"archive", "--to", "out", "extract", "odd.tar"});
		test.check("a blank size is 0, a binary one is read, and that of a hard link does not matter",
			extracted.exit == 0 && files::isFile("out/blank") && test.read("out/binary") == "text\n" && test.read("out/hard") == "text\n",
			extracted.all());
	}

	const testGroup GROUP("defects", {
		{"archive names with a NUL byte", namesWithNul},
		{"link targets with a NUL byte", targetsWithNul},
		{"folders an extraction enters", foldersEntered},
		{"links no system can make", impossibleLinks},
		{"a damaged link in a zip", damagedLink},
		{"tar sizes that are none", sizes},
		{"unusual tar sizes", unusualSizes},
	});
}
