// The format is told at any length and whatever the padding.
#include "encodedText.h"
#include "testCase.h"

namespace {
	constexpr long long MANY = 1100000;

	void longTexts(testCase& test) {
		const auto isTold = [&test](const std::string& label, const std::string& format, const std::string& text) {
			test.same(label, encodedText::detect(text), format);
		};
		isTold("bits", "binary", text::repeat("01000001 ", MANY));
		isTold("a JSON string", "json", "\"" + text::repeat("\\u00e9", MANY) + "\"");
		isTold("a list of hex numbers", "hex", text::repeat("0x41, ", MANY));
		isTold("a list of numbers", "decimal", text::repeat("104, ", MANY) + "105");
		isTold("a form", "form", text::repeat("a=1&", MANY) + "b=2");
		isTold("the names of characters", "escapes", text::repeat("U+0041 ", MANY));
		isTold("a row of a dump", "hex", "00000000: " + text::repeat("41 ", MANY) + " A");
		isTold("one number", "hex", "0x" + text::repeat("41", MANY));
	}

	void longTextsRead(testCase& test) {
		const std::string plain = text::repeat("A", MANY);
		const auto isRead = [&](const std::string& label, const std::string& format, const std::string& text) {
			test.check(label, encodedText::decode(text, format) == plain);
		};
		isRead("quoted escapes lose their quotes", "escapes", "\"" + text::repeat("\\x41", MANY) + "\"");
		isRead("the names of characters", "escapes", text::repeat("U+0041 ", MANY));
		isRead("a row of a dump, without its offset", "hex", "00000000: " + text::repeat("41 ", MANY) + " A");
	}

	void longTextsOfNoFormat(testCase& test) {
		for(const std::string& unit : Strings{"word ", ".", "a=b;", "a/", "=?", "&a", "0x", "=", "U+", "\"", "0: "}) {
			test.write("long.txt", text::repeat(unit, 16000000 / static_cast<long long>(unit.size())) + "!");
			const programAnswer answer = test.ft({"decode", "--file", "long.txt"});
			test.answers("no format: many " + unit, answer, 2, "could not tell how this text is encoded");
			test.inTime("and it is said in time", answer, 10);
		}
	}

	void nearShapes(testCase& test) {
		for(const std::string& text : Strings{"0100000 01000001", "0b", "104, 101, 108", "104, 101, 108, 12345678",
			"a=1&", "a&b=1", "a=1&b=2&&c=3", "0x41, 0x123", "0x123", "0x1234, 0x5678",
			"\"a\\n\" and \"b\"x", "U+0041 U+00410000"}) {
			test.same("no format: " + text, encodedText::detect(text), "");
		}
	}

	void oneHexNumber(testCase& test) {
		for(const std::string& number : Strings{"0x48656c6c6f", "0X48656C6C6F"}) {
			test.answers("the bytes of " + number, test.ft({"decode", number}), 0, "decoded hex (auto-detected)");
			test.same("read " + number, encodedText::decode(number, "hex"), "Hello");
		}
	}

	void compressedWithoutPadding(testCase& test) {
		const std::string gzip = "H4sIAAAAAAAC/8tIzcnJzwARAGiXjPUKAAAA";
		test.answers("gzip in base64 that needs no padding", test.ft({"decode", gzip}), 0,
			"decoded base64, then gzip (auto-detected): 10 bytes");
		test.answers("nor does it in the alphabet for URLs", test.ft({"decode", text::replace("/", "_", gzip)}), 0,
			"decoded base64url, then gzip (auto-detected): 10 bytes");
		test.answers("lzma, which has no mark", test.ft({"decode", "XQAAgAD//////////wA0GUnujnEuFY0CS//+rvAA"}), 0,
			"decoded base64, then lzma (auto-detected): 11 bytes");
		test.same("the mark of gzip alone is none", encodedText::detect("H4sIAAAAAAAC"), "");
	}

	const testGroup GROUP("decode", {{"long texts are told", longTexts}, {"long texts are read", longTextsRead},
		{"long texts of no format", longTextsOfNoFormat}, {"near shapes", nearShapes}, {"one hex number", oneHexNumber},
		{"compressed data without padding", compressedWithoutPadding}});
}
