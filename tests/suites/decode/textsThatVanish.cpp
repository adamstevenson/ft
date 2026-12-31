// What ft decode reads is neither lost, changed nor called damaged without a word.
#include "compression.h"
#include "encodedText.h"
#include "testCase.h"

#include <algorithm>

namespace {
	constexpr std::size_t MOST_BYTES = 268435456;
	constexpr const char* TOO_LARGE = " content is over 256MB unpacked, more than decode reads";

	// This many zeros, which are not held in memory.
	class zeroStream : public byteStream {
	public:
		explicit zeroStream(std::size_t left) : left(left) {}

	protected:
		long long fill(char* into, std::size_t size) override {
			const std::size_t given = std::min(size, left);
			std::fill_n(into, given, '\0');
			left -= given;
			return static_cast<long long>(given);
		}

	private:
		std::size_t left;
	};

	std::string packedZeros(std::size_t count, const std::string& format) {
		return compression::packed(std::make_unique<zeroStream>(count), format)->rest();
	}

	void isDecoded(testCase& test, const std::string& format, const std::string& written, const std::string& plain) {
		test.same(format + " " + plain, encodedText::decode(written, format), plain);
	}

	void isRefused(testCase& test, const std::string& format, const std::string& written) {
		test.answers("refused: " + written, test.ft({"decode", "--as", format, written}), 1, "this is not valid " + format);
	}

	void largeContent(testCase& test) {
		constexpr std::size_t MEMBER = 16777216;
		const std::string packed = text::repeat(packedZeros(MEMBER, "gzip"), MOST_BYTES / MEMBER + 1);
		const std::string words = std::string("the gzip") + TOO_LARGE;
		test.write("large.gz", packed);
		test.write("large.txt", encodedText::encode(packed, "base64"));
		test.answers("too large as asked", test.ft({"decode", "--as", "gzip", "--file", "large.gz"}), 1, words);
		test.answers("too large as told", test.ft({"decode", "--file", "large.gz"}), 1, words);
		test.answers("too large in base64", test.ft({"decode", "--as", "gzip", "--file", "large.txt"}), 1, words);
		test.write("large.zlib", packedZeros(MOST_BYTES + 1, "zlib"));
		test.answers("zlib is told by its content, however large", test.ft({"decode", "--file", "large.zlib"}), 1,
			std::string("the zlib") + TOO_LARGE);
	}

	void damagedContent(testCase& test) {
		const std::string packed = encodedText::encode(text::repeat("a line of text\n", 100), "gzip");
		const std::string cut = packed.substr(0, packed.size() / 2);
		const std::string words = "this is not valid gzip: unexpected end of file";
		test.write("cut.gz", cut);
		test.answers("cut short", test.ft({"decode", "--as", "gzip", "--file", "cut.gz"}), 1, words);
		test.answers("cut short in base64", test.ft({"decode", "--as", "gzip", encodedText::encode(cut, "base64")}), 1, words);
		test.answers("no gzip at all", test.ft({"decode", "--as", "gzip", "!0 v"}), 1,
			"this is not valid gzip: incorrect header check");
		const std::string zlib = encodedText::encode(text::repeat("a line of text\n", 100), "zlib");
		test.same("damaged zlib is not told, and no failure", encodedText::detect(zlib.substr(0, zlib.size() / 2)), "");
		test.same("sound zlib is", encodedText::detect(zlib), "zlib");
	}

	void plusesOfUrls(testCase& test) {
		isDecoded(test, "url", "https://x.test/c++%20lib", "https://x.test/c++ lib");
		isDecoded(test, "url", "https://x.test/c++?q=a+b%2Bc#d+e%20f", "https://x.test/c++?q=a b+c#d+e f");
		isDecoded(test, "url", "https://x.test/a+b#c+d?e+f", "https://x.test/a+b#c+d?e+f");
		isDecoded(test, "url", "git+ssh://x.test/a%2Fb\n", "git+ssh://x.test/a/b\n");
		isDecoded(test, "url", "a+b%20c", "a b c");
		isDecoded(test, "url", "/c+d?q=a+b", "/c d?q=a b");
		isDecoded(test, "url", "to=https://x.test/a+b", "to=https://x.test/a b");
	}

	void blanksInDataUris(testCase& test) {
		isDecoded(test, "data", "data:text/html; charset=utf-8,a%20b", "a b");
		isDecoded(test, "data", "data:text/plain; charset=utf-8; base64,aGk=", "hi");
		isDecoded(test, "data", "data:text/plain;charset=utf-8; BASE64,aGk=", "hi");
		isDecoded(test, "data", "data:;base64,aGk=", "hi");
		isDecoded(test, "data", "data:text/plain;,a+b", "a+b");
		test.same("one with blanks is told", encodedText::detect("data:text/html; charset=utf-8,<b>"), "data");
		test.same("a sentence is none", encodedText::detect("data:some; more, and the rest"), "");
	}

	void namesInOtherCharsets(testCase& test) {
		isDecoded(test, "php", "O:3:\"\xe9t\xe9\":1:{s:1:\"a\";i:1;}", R"~({"__class":"0xe974e9","a":1})~");
		isDecoded(test, "php", "C:3:\"\xe9t\xe9\":3:{xyz}", R"~({"__class":"0xe974e9","__data":"xyz"})~");
		isDecoded(test, "php", "E:9:\"Suit:Caf\xe9\";", "\"0x537569743a436166e9\"");
		isDecoded(test, "php", "a:2:{i:0;O:1:\"A\":0:{}i:1;r:2;}", R"~([{"__class":"A"},"reference to value 2"])~");
		for(const char* broken : {"a:1:{i:0;R:\xff;}", "R:;", "r:one;"}) isRefused(test, "php", broken);
	}

	void numbersPastADouble(testCase& test) {
		isDecoded(test, "php", "d:1e999;", "\"Infinity\"");
		isDecoded(test, "php", "a:2:{i:0;d:-1.0E+999;i:1;d:0.5;}", "[\"-Infinity\",0.5]");
	}

	void truthValues(testCase& test) {
		isDecoded(test, "php", "a:2:{i:0;b:1;i:1;b:0;}", "[true,false]");
		for(const char* broken : {"b:2;", "b:;", "b:01;", "b:true;"}) isRefused(test, "php", broken);
	}

	const testGroup GROUP("decode", {{"content too large to unpack", largeContent},
		{"why compressed content is not valid", damagedContent}, {"pluses of urls", plusesOfUrls},
		{"blanks in data URIs", blanksInDataUris}, {"php names in other charsets", namesInOtherCharsets},
		{"php numbers past a double", numbersPastADouble}, {"php truth values", truthValues}});
}
