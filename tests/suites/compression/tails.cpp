// What follows the end of compressed content: padding is passed over, and nothing else goes without a word.
#include "compression.h"
#include "files.h"
#include "testCase.h"
#include "unreadTails.h"

namespace {
	constexpr std::size_t ANY_LENGTH = 1 << 30;
	// More than is read at once.
	constexpr std::size_t LONG = 200000;
	const Strings REFUSING = {"zstd", "lz4", "brotli"};
	const Strings LENIENT = {"gzip", "bzip2", "zlib", "deflate"};

	std::string packedText(const std::string& plain, const std::string& format) {
		return compression::packed(byteStream::ofText(plain), format)->rest();
	}

	// The text, or why there is none.
	std::string readFrom(const std::string& packed, const std::string& format) {
		return compression::unpackedText(packed, format, ANY_LENGTH).value_or(files::lastProblem());
	}

	void refused(testCase& test) {
		for(const std::string& format : REFUSING) {
			const std::string one = packedText("one\n", format);
			const std::string reason = "what follows the " + format + " content is not " + format;
			test.same("text after " + format + " is refused", readFrom(one + "ERROR two\n", format), reason);
			test.check("nothing is noted besides", unreadTails::taken().empty());
			const std::string filling = packedText(std::string(LONG, 'a'), format);
			test.same("after more than one buffer of text as well", readFrom(filling + "ERROR two\n", format), reason);
		}
		for(const char* format : {"zstd", "lz4"}) {
			const std::string one = packedText("one\n", format);
			std::string damaged = one;
			damaged[0] = static_cast<char>(damaged[0] ^ 0x80);
			test.same(std::string("a second part of ") + format + " whose first byte is damaged is refused",
				readFrom(one + damaged, format), std::string("what follows the ") + format + " content is not " + format);
			test.same("so is text after zeros", readFrom(one + std::string(LONG, '\0') + "ERROR two\n", format),
				std::string("what follows the ") + format + " content is not " + format);
		}
	}

	void noted(testCase& test) {
		for(const std::string& format : LENIENT) {
			const std::string one = packedText("one\n", format);
			test.same("text after " + format + " leaves what came before", readFrom(one + "ERROR two\n", format), "one\n");
			const std::vector<unreadTails::tail> tails = unreadTails::taken();
			test.same("and is noted once", std::ssize(tails), 1);
			if(tails.empty()) continue;
			test.same("with its format", tails[0].format, format);
			test.same("and without a file", tails[0].path, "");
			test.check("the note is given once", unreadTails::taken().empty());
		}
	}

	void notedWithTheirFile(testCase& test) {
		test.write("a.gz", packedText("one\n", "gzip") + "ERROR two\n");
		for(int reading = 0; reading < 2; reading++) {
			const std::unique_ptr<byteStream> stream = compression::openedFile("a.gz", "gzip");
			if(!stream) test.stop(files::lastProblem());
			test.same("the file is read", stream->rest(), "one\n");
			test.check("as sound", stream->isSound());
		}
		compression::unpackedText(files::read("a.gz").value_or(""), "gzip", ANY_LENGTH, "a.gz");
		const std::vector<unreadTails::tail> tails = unreadTails::taken();
		test.same("a file read several ways is noted once", std::ssize(tails), 1);
		if(!tails.empty()) test.same("by its path", tails[0].path, "a.gz");
	}

	void padding(testCase& test) {
		for(const char* format : {"gzip", "bzip2", "zstd", "lz4"}) {
			const std::string one = packedText("one\n", format);
			const std::string two = packedText("two\n", format);
			for(const std::size_t length : {std::size_t{1}, std::size_t{512}, LONG}) {
				const std::string zeros(length, '\0');
				const std::string label = std::to_string(length) + " zeros after " + format;
				test.same(label + " are passed over", readFrom(one + zeros, format), "one\n");
				test.same(label + " end no content that goes on", readFrom(one + zeros + two, format), "one\ntwo\n");
			}
		}
		test.check("none of them is noted", unreadTails::taken().empty());
	}

	void readersRefuse(testCase& test) {
		test.write("a.zst", packedText("one\n", "zstd") + "ERROR two\n");
		test.answers("show refuses the file", test.ft({"show", "a.zst"}), 1, "a.zst is zstd-compressed but does not decompress");
		test.answers("so does grep", test.ft({"grep", "ERROR", "a.zst"}), 1, "a.zst is zstd-compressed but does not decompress");
		test.answers("and archive with the reason", test.ft({"archive", "list", "a.zst"}), 1,
			"does not decompress: what follows the zstd content is not zstd");
	}

	void readersNote(testCase& test) {
		test.write("a.gz", packedText("one\n", "gzip") + "ERROR two\n");
		const std::string note = "what follows the gzip content of a.gz";
		test.answers("show notes the tail", test.ft({"show", "a.gz"}), 0, note);
		test.answers("so does grep without a match", test.ft({"grep", "ERROR", "a.gz"}), 2, note);
	}

	const testGroup GROUP("compression", {{"tails that are refused", refused}, {"tails that are noted", noted},
		{"tails of files", notedWithTheirFile}, {"padding", padding}, {"readers of a file with a tail", readersRefuse},
		{"notes of tails", readersNote}});
}
