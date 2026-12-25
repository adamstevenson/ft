// Dumps whose offsets or bits could be taken for the bytes they show.
#include "encodedText.h"
#include "testCase.h"

namespace {
	const std::string FOUR_OCTETS = "01101000 01100101 01101100 01101100";

	void dumpsOfBits(testCase& test) {
		const auto isRead = [&test](const std::string& label, const std::string& dump, const std::string& bytes) {
			test.same(label + ", told", encodedText::detect(dump), "hex");
			test.same(label, encodedText::decode(dump, "hex"), bytes);
		};
		isRead("a row of xxd -b", "00000000: " + FOUR_OCTETS + "  hell", "hell");
		isRead("a short row, filled with blanks",
			"00000000: 01100001 01100010                                      ab", "ab");
		isRead("two rows", "00000000: " + FOUR_OCTETS + " 01101111 00100000  hello \n"
			"00000006: 01111001 01101111                                      yo", "hello yo");
		isRead("rows told by their offsets", "00000000: " + FOUR_OCTETS + "\n00000004: 01101111", "hello");
		isRead("rows of bits that repeat", "00000000: 01100001 01100001  aa\n*\n00000006: 01100010  b", "aaaaaab");
	}

	void digitsLikeBits(testCase& test) {
		const std::string zeros = "00000000 00000000 00000000 00000000";
		test.same("zeros of xxd -g4", encodedText::decode("00000000: " + zeros + "  ................", "hex"),
			std::string(16, '\0'));
		test.same("told by their offsets", encodedText::decode("00000000: " + zeros + "\n00000010: " + zeros, "hex"),
			std::string(32, '\0'));
		test.same("zeros in pairs", encodedText::decode("00000000: 0000 0000", "hex"), std::string(4, '\0'));
		test.answers("nothing tells", test.ft({"decode", "--as", "hex", "00000000: " + zeros}), 1,
			"this dump may hold bits or hex digits");
	}

	void dumpsNotRead(testCase& test) {
		for(const std::string& dump : Strings{"0000000 68 65 6c 6c 6f 0a\n0000006\n", "0000000 6568 6c6c 0a6f\n0000006",
			"0000000 000000 000000\n*\n0000040"}) {
			test.answers("a dump of od or hexdump: " + dump, test.ft({"decode", "--as", "hex", dump}), 1,
				"ft reads those of xxd and hexdump -C");
			test.same("is not told as hex", encodedText::detect(dump), "");
		}
		test.same("groups of seven digits on one line are digits", encodedText::decode("4865616 1", "hex"), "Heaa");
	}

	const testGroup GROUP("decode", {{"dumps of bits", dumpsOfBits}, {"digits like bits", digitsLikeBits},
		{"dumps that are not read", dumpsNotRead}});
}
