// The compression formats themselves: what ft writes it reads again, and other programs' files as well.
#include "compression.h"
#include "encodedText.h"
#include "files.h"
#include "process.h"
#include "testCase.h"
#include "xxHash32.h"

namespace {
	constexpr std::size_t ANY_LENGTH = 1 << 30;
	const Strings WRITTEN = {"gzip", "xz", "lzma", "bzip2", "zstd", "lz4", "brotli", "zlib", "deflate"};

	std::string packedText(const std::string& plain, const std::string& format) {
		return compression::packed(byteStream::ofText(plain), format)->rest();
	}

	// Bytes nothing can make shorter, the same in every run.
	std::string noise(std::size_t length) {
		std::string bytes;
		std::uint32_t state = 2463534242U;
		for(std::size_t made = 0; made < length; made++) {
			state ^= state << 13;
			state ^= state >> 17;
			state ^= state << 5;
			bytes += static_cast<char>(state >> 24);
		}
		return bytes;
	}

	std::string logLines(int count) {
		std::string lines;
		for(int number = 1; number <= count; number++) {
			lines += "2026-11-27T02:10:" + std::to_string(number % 60) + "Z INFO request " + std::to_string(number * 7919)
				+ " served in " + std::to_string(number % 97) + " ms\n";
		}
		return lines;
	}

	void readBack(testCase& test) {
		const std::vector<std::pair<std::string, std::string>> contents = {{"nothing", ""}, {"one byte", "x"},
			{"a line", "hello\n"}, {"a long run", std::string(1000000, 'a')}, {"log lines", logLines(20000)},
			{"noise", noise(300000)}, {"noise, then the same again", noise(70000) + noise(70000)}};
		for(const std::string& format : WRITTEN) {
			for(const auto& [name, content] : contents) {
				const std::string packed = packedText(content, format);
				const std::optional<std::string> read = compression::unpackedText(packed, format, ANY_LENGTH);
				test.check(format + " gives back " + name, read == content, files::lastProblem());
			}
			const std::string packed = packedText(logLines(5000), format);
			test.check(format + " makes log lines at least three times shorter", packed.size() * 3 < logLines(5000).size());
		}
	}

	void damaged(testCase& test) {
		const std::string content = logLines(5000);
		for(const std::string& format : WRITTEN) {
			const std::string packed = packedText(content, format);
			const std::string half = packed.substr(0, packed.size() / 2);
			test.check(format + " cut off is refused", !compression::unpackedText(half, format, ANY_LENGTH));
			test.same(format + " cut off says so", files::lastProblem(), "unexpected end of file");
			test.check(format + " over the limit is refused", !compression::unpackedText(packed, format, content.size() - 1));
			std::string changed = packed;
			changed[packed.size() / 2] = static_cast<char>(changed[packed.size() / 2] ^ 0x55);
			test.check(format + " with a changed byte does not pass for sound",
				compression::unpackedText(changed, format, ANY_LENGTH) != content);
		}
	}

	void severalMembers(testCase& test) {
		for(const char* format : {"gzip", "xz", "bzip2", "zstd", "lz4"}) {
			const std::string both = packedText("one\n", format) + packedText("two\n", format);
			test.same(std::string(format) + " files put together are read as one",
				compression::unpackedText(both, format, ANY_LENGTH).value_or("none"), "one\ntwo\n");
		}
		test.same("zeros after a gzip member are padding",
			compression::unpackedText(packedText("one\n", "gzip") + std::string(512, '\0'), "gzip", ANY_LENGTH).value_or("none"),
			"one\n");
	}

	// The mark of a frame without data, one of 16, its length and its content.
	std::string skippable(std::size_t length) {
		std::string frame = "\x5e\x2a\x4d\x18";
		for(int byte = 0; byte < 4; byte++) frame += static_cast<char>(length >> 8 * byte & 0xFF);
		return frame + std::string(length, 'n');
	}

	void framesWithoutData(testCase& test) {
		// More than is read at once.
		constexpr std::size_t LONG = 200000;
		for(const char* format : {"zstd", "lz4"}) {
			const std::string one = packedText("one\n", format);
			const std::string two = packedText("two\n", format);
			for(const std::size_t length : {std::size_t{0}, std::size_t{4}, LONG}) {
				const std::string empty = skippable(length);
				const std::string file = empty + one + empty + skippable(4) + two + empty;
				test.same(format + (" is read past frames of " + std::to_string(length) + " bytes without data"),
					compression::unpackedText(file, format, ANY_LENGTH).value_or(files::lastProblem()), "one\ntwo\n");
			}
			test.same(std::string(format) + " is known behind such frames",
				compression::formatIn(skippable(4) + skippable(0) + one), format);
			test.check(std::string(format) + " cut off in one is refused",
				!compression::unpackedText(one + skippable(LONG).substr(0, LONG / 2), format, ANY_LENGTH));
		}
		test.same("one that is longer than the bytes at hand is of zstd",
			compression::formatIn(skippable(LONG).substr(0, 100)), "zstd");
		test.same("text behind one is of no format", compression::formatIn(skippable(4) + "some text\n"), "");
		test.same("text that starts with the same letter is text", compression::formatIn("PATH=/bin\n"), "");
	}

	void formatsTold(testCase& test) {
		for(const char* format : {"gzip", "xz", "lzma", "bzip2", "zstd", "lz4"}) {
			test.same(std::string(format) + " is known by its first bytes",
				compression::formatIn(packedText(logLines(100), format)), format);
			test.same(std::string(format) + " of nothing is as well", compression::formatIn(packedText("", format)), format);
		}
		const std::string brotli = packedText(logLines(100), "brotli");
		test.same("brotli is known with its name", compression::formatOf("app.js.br", brotli), "brotli");
		test.same("but not without", compression::formatOf("app.js", brotli), "");
		test.same("text in a file named .br is text", compression::formatOf("locale.br", "Demat d'an holl\n"), "");
		test.same("so are bytes that are no brotli", compression::formatOf("x.br", noise(4000)), "");
		test.same("text that starts like bzip2 is text", compression::formatIn("BZh9 is how a bzip2 file starts\n"), "");
		test.same("a name tells its format", compression::formatNamed("logs/APP.LOG.XZ"), "xz");
		test.same("one without a suffix tells none", compression::formatNamed("gz"), "");
	}

	// The files other programs make, and theirs of what ft makes.
	void otherPrograms(testCase& test) {
		const std::string content = logLines(5000);
		test.write("plain.log", content);
		const std::vector<std::pair<std::string, std::string>> programs = {{"gzip", "gzip"}, {"xz", "xz"},
			{"lzma", "xz --format=lzma"}, {"bzip2", "bzip2"}, {"zstd", "zstd"}, {"zstd", "zstd -19 --long"}, {"lz4", "lz4"},
			{"brotli", "brotli"}};
		for(const auto& [format, command] : programs) {
			if(process::find(text::split(" ", command)[0]).empty()) continue;
			const programAnswer theirs = programAnswer::ofShell(command + " -c < plain.log");
			test.check("what " + command + " writes is read",
				compression::unpackedText(theirs.output, format, ANY_LENGTH) == content, theirs.errors);
			const programAnswer read = programAnswer::ofShell(command + " -dc", {.input = packedText(content, format)});
			test.check(command + " reads what ft writes", read.output == content, read.errors);
		}
		const programAnswer blocks = programAnswer::ofShell("xz --check=sha256 --block-size=65536 -c < plain.log");
		test.check("xz in several blocks is read", compression::unpackedText(blocks.output, "xz", ANY_LENGTH) == content);
	}

	// A frame of liblz4 with all a frame may have: blocks that copy from the one before, its size and every checksum.
	void lz4Frame(testCase& test) {
		const std::string frame = "04224d185c407011010000000000e3120100008f61626364656667680800" + text::repeat("ff", 256)
			+ "e0506465666768c1b484f81b0000000f0800" + text::repeat("ff", 17) + "695064656667689d65571a0000000005088742";
		test.check("a frame with every part is read",
			compression::unpackedText(encodedText::decode(frame, "hex"), "lz4", ANY_LENGTH) == text::repeat("abcdefgh", 8750),
			files::lastProblem());
		const std::string changed = encodedText::decode(text::replace("9d65571a", "9d65571b", frame), "hex");
		test.check("one whose block checksum differs is refused", !compression::unpackedText(changed, "lz4", ANY_LENGTH));
		test.same("with that as the reason", files::lastProblem(), "incorrect block checksum");
	}

	// Few machines have the lz4 program, and more its library.
	void lz4Library(testCase& test) {
		test.write("unpack.py", R"(import ctypes, sys
library = ctypes.CDLL('liblz4.so.1')
context = ctypes.c_void_p()
library.LZ4F_createDecompressionContext(ctypes.byref(context), 100)
library.LZ4F_decompress.restype = ctypes.c_size_t
packed = sys.stdin.buffer.read()
at = 0
while at < len(packed):
	room = ctypes.create_string_buffer(1 << 22)
	filled = ctypes.c_size_t(1 << 22)
	taken = ctypes.c_size_t(len(packed) - at)
	code = library.LZ4F_decompress(context, room, ctypes.byref(filled), packed[at:], ctypes.byref(taken), None)
	if library.LZ4F_isError(ctypes.c_size_t(code)): sys.exit('damaged')
	sys.stdout.buffer.write(room.raw[:filled.value])
	at += taken.value
)");
		if(programAnswer::of({"python3", "-c", "import ctypes; ctypes.CDLL('liblz4.so.1')"}).exit != 0) return;
		const Strings contents = {"short\n", logLines(120000), noise(5000000), std::string(9000000, 'a')};
		for(const std::string& content : contents) {
			const programAnswer read = programAnswer::of({"python3", "unpack.py"}, {.input = packedText(content, "lz4")});
			test.check("liblz4 reads " + std::to_string(content.size()) + " bytes written here", read.output == content,
				read.errors);
		}
	}

	void checksum(testCase& test) {
		const auto sumOf = [](std::string_view bytes) { return static_cast<long long>(xxHash32::of(bytes)); };
		test.same("the checksum of nothing", sumOf(""), 0x02CC5D05LL);
		test.same("of a few bytes", sumOf("abc"), 0x32D153FFLL);
		test.same("of more than a stripe", sumOf("Nobody inspects the spammish repetition"), 0xE2293B2FLL);
		xxHash32 pieces;
		for(const char byte : std::string("Nobody inspects the spammish repetition")) pieces.add(std::string_view(&byte, 1));
		test.same("and the same byte by byte", static_cast<long long>(pieces.sum()), 0xE2293B2FLL);
	}

	const testGroup GROUP("compression", {{"what is written is read back", readBack}, {"damaged content", damaged},
		{"several members", severalMembers}, {"frames without data", framesWithoutData},
		{"formats are told apart", formatsTold}, {"other programs", otherPrograms},
		{"an lz4 frame", lz4Frame}, {"the lz4 library", lz4Library}, {"checksum", checksum}});
}
