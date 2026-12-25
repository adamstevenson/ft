// The formats of files that are hard to tell: those that mark nothing, hold nothing or begin with a long empty frame.
#include "compression.h"
#include "process.h"
#include "testCase.h"

namespace {
	const std::vector<std::pair<std::string, std::string>> SUFFIXES = {{"gzip", ".gz"}, {"xz", ".xz"}, {"bzip2", ".bz2"},
		{"zstd", ".zst"}, {"lz4", ".lz4"}, {"brotli", ".br"}, {"lzma", ".lzma"}};

	std::string packedText(const std::string& plain, const std::string& format) {
		return compression::packed(byteStream::ofText(plain), format)->rest();
	}

	void filesOfNothing(testCase& test) {
		test.write("empty.txt", "");
		for(const auto& [format, suffix] : SUFFIXES) {
			const std::string packed = "empty.txt" + suffix;
			test.answers("an empty file is written as " + suffix, test.ft({"archive", "create", packed, "empty.txt"}), 0,
				"created " + packed);
			test.answers("list reads it", test.ft({"archive", "list", packed}), 0, "0 bytes unpacked");
			test.answers("show reads it", test.ft({"show", packed}), 0, "empty, 0 lines, " + format + "-compressed");
		}
		// What other programs write for it, by the size of their window.
		for(const char* packed : {"\x06", "\x33", "\x3b", "\x3f", "\xa1\x01"}) {
			test.same("brotli of nothing is known", compression::formatOf("a.br", packed), "brotli");
		}
		test.same("one letter in a file named .br is text", compression::formatOf("a.br", "x"), "");
	}

	// 6 KB that hold 8 GB, as only a program for brotli with the largest window makes them that small.
	void hugeBrotli(testCase& test) {
		if(process::find("node").empty()) return;
		const programAnswer packed = programAnswer::of({"node", "-e", R"(
const zlib = require('zlib');
const BUFFERS = 512;
const key = zlib.constants;
const packer = zlib.createBrotliCompress({params: {[key.BROTLI_PARAM_QUALITY]: 5, [key.BROTLI_PARAM_LGWIN]: 24}});
packer.pipe(process.stdout);
const zeros = Buffer.alloc(1 << 24);
let written = 0;
function write() {
	while(written < BUFFERS) {
		written++;
		if(!packer.write(zeros)) return packer.once('drain', write);
	}
	packer.end();
}
write();
)"});
		test.check("there is such a file", packed.exit == 0 && packed.output.size() < 65536, packed.errors);
		test.write("bomb/zeros.bin.br", packed.output);
		const programAnswer shown = test.ft({"show", "bomb/zeros.bin.br"});
		test.answers("it is told as binary", shown, 1, "is brotli-compressed binary");
		test.inTime("at once", shown, 2);
		test.inTime("and a walk does not stop at it", test.ft({"grep", "--recursive", "ERROR", "bomb"}), 2);
	}

	void lzmaSettings(testCase& test) {
		if(process::find("xz").empty()) return;
		const std::string content = "alpha\nbeta\ngamma ERROR here\ndelta\n";
		for(const char* setting : {"lc=4", "lc=0", "lp=1", "pb=0", "lc=0,lp=4,pb=4", "lc=0,lp=0,pb=0"}) {
			const programAnswer packed = programAnswer::of({"xz", "--format=lzma", std::string("--lzma1=") + setting, "-c"},
				{.input = content});
			test.same(std::string("lzma with ") + setting + " is known by its name",
				compression::formatOf("a.LZMA", packed.output), "lzma");
			test.same("but not without", compression::formatOf("a.bin", packed.output), "");
			test.write("a.txt.lzma", packed.output);
			test.answers("grep reads it", test.ft({"grep", "ERROR", "a.txt.lzma"}), 0, "3:gamma ERROR here");
		}
		std::string impossible = packedText(content, "lzma");
		// lc=8 and lp=4, which no program takes.
		impossible[0] = '\x2c';
		test.same("settings that cannot be are none", compression::formatOf("a.lzma", impossible), "");
		test.same("text in a file named .lzma is text", compression::formatOf("a.lzma", content), "");
	}

	void lz4BehindLongFrame(testCase& test) {
		constexpr std::size_t FRAME_BYTES = 70000;
		const std::string mark = "\x50\x2a\x4d\x18";
		const std::string frame = mark + std::string("\x70\x11\x01\x00", 4) + std::string(FRAME_BYTES, '\0');
		const std::string file = frame + packedText("ERROR one\n", "lz4");
		test.write("skip.lz4", file);
		test.answers("show reads the lz4 behind a frame longer than its head", test.ft({"show", "skip.lz4"}), 0,
			"1:ERROR one");
		test.write("skip.bin", file);
		test.answers("without the name the file is not taken for empty", test.ft({"show", "skip.bin"}), 1,
			"does not decompress");
	}

	const testGroup GROUP("compression", {{"files of nothing", filesOfNothing},
		{"brotli that unpacks to gigabytes", hugeBrotli, company::none}, {"settings of lzma", lzmaSettings},
		{"lz4 behind a long frame", lz4BehindLongFrame}});
}
