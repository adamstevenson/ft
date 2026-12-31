// Dumps and digits that were read as other bytes than those they show.
#include "encodedText.h"
#include "testCase.h"
#include "text.h"

namespace {
	const std::string ZEROS = "0000 0000 0000 0000 0000 0000 0000 0000  ................";

	void isRefused(testCase& test, const std::string& format, const std::string& text, const std::string& words) {
		test.answers("refused: " + text, test.ft({"decode", "--as", format, text}), 1, words);
	}

	void sixDigitOffsets(testCase& test) {
		for(const std::string& dump : Strings{"000000 68 65 6c 6c 6f 0a\n000006", "000000 6568 6c6c 0a6f\n000006\n",
			"000000 61 61 61 61 61 61 61 61 61 61 61 61 61 61 61 61\n*\n000020 62\n000021",
			"000000 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00\n*\n1000000"}) {
			isRefused(test, "hex", dump, "ft reads those of xxd and hexdump -C");
			test.same("is not told as hex: " + dump, encodedText::detect(dump), "");
		}
		const auto isPlain = [&test](const std::string& digits, const std::string& bytes) {
			test.same("told as hex: " + digits, encodedText::detect(digits), "hex");
			test.same("all of it is bytes: " + digits, encodedText::decode(digits, "hex"), bytes);
		};
		isPlain("000000\nffffff", std::string("\0\0\0\xff\xff\xff", 6));
		isPlain("000000 616263\n616263\n414243", std::string("\0\0\0abcabcABC", 12));
		isPlain("616263 616263\n616264", "abcabcabd");
	}

	void missingRows(testCase& test) {
		const std::string first = "00000000: " + ZEROS + "\n";
		isRefused(test, "hex", first + "00000020: 6869  hi",
			"the offset 00000020 of this dump does not follow the rows before it, which end at 00000010");
		isRefused(test, "hex", first + "00000008: 6869  hi", "the offset 00000008 of this dump does not follow");
		isRefused(test, "hex", "00000000  68 69  |hi|\n00000003",
			"the offset 00000003 of this dump does not follow the rows before it, which end at 00000002");
		isRefused(test, "hex", "00000000: " + ZEROS + "\n*\n00000040: " + ZEROS + "\n00000060: 6869  hi",
			"the offset 00000060 of this dump does not follow the rows before it, which end at 00000050");
		isRefused(test, "hex", "00000000: 01100001 01100010  ab\n00000003: 01100011  c", "which end at 00000002");
		test.answers("also where nobody named the format", test.ft({"decode", first + "00000020: 6869  hi"}), 1,
			"the offset 00000020 of this dump does not follow");
		test.same("a dump of a part of a file", encodedText::decode("00000100: 6869  hi\n00000102: 6869  hi", "hex"),
			"hihi");
	}

	void decimalOffsets(testCase& test) {
		const auto isRead = [&test](const std::string& label, const std::string& dump, const std::string& bytes) {
			test.same(label + ", told", encodedText::detect(dump), "hex");
			test.same(label, encodedText::decode(dump, "hex"), bytes);
		};
		const std::string first = "00000000: " + ZEROS + "\n";
		isRead("rows of xxd -d", first + "00000016: " + ZEROS + "\n00000032: 6869  hi", std::string(32, '\0') + "hi");
		isRead("rows of xxd -d that repeat", first + "*\n00000048: 6869  hi", std::string(48, '\0') + "hi");
		isRead("told by a later row", first + "*\n00000080: " + ZEROS + "\n00000096: 6869  hi",
			std::string(96, '\0') + "hi");
		const std::string words = "00000000 00000000 00000000 00000000";
		isRead("zeros of xxd -d -g4 without their text", "00000000: " + words + "\n00000016: " + words,
			std::string(32, '\0'));
		isRefused(test, "hex", first + "00000016: " + ZEROS + "\n00000048: 6869  hi", "the offset 00000016 of this dump");
	}

	void singleDigits(testCase& test) {
		const auto isRead = [&test](const std::string& digits, const std::string& bytes) {
			test.same("read " + digits, encodedText::decode(digits, "hex"), bytes);
		};
		const std::string address("\x08\x00\x27\xab\xcd\xef", 6);
		for(const std::string& written : Strings{"8:0:27:ab:cd:ef", "8-0-27-ab-cd-ef", "8,0,27,ab,cd,ef",
			"8; 0; 27; ab; cd; ef", "8 0 27 ab cd ef", "[8, 0, 27, ab, cd, ef]", "08:00:27:ab:cd:ef", "0800:27ab:cdef"}) {
			isRead(written, address);
		}
		isRead("8:0:27", std::string("\x08\0\x27", 3));
		isRead("4865616 1", "Heaa");
		isRead("486 5:61", "Hea");
		isRead("6::8", "h");
		isRefused(test, "hex", "8", "this is not valid hex");
	}

	void prefixedBits(testCase& test) {
		const auto isRead = [&test](const std::string& digits, const std::string& bytes) {
			test.same("read " + digits, encodedText::decode(digits, "binary"), bytes);
		};
		isRead("0b110, 0b10001", "\x06\x11");
		isRead("[0b1101000, 0b1101001]", "hi");
		isRead("0b0110_1000 0b110_1001", "hi");
		isRead("0b0110100001101001", "hi");
		isRead("0b01101000 01101001", "hi");
		isRead("0110 1000 0110 1001", "hi");
		const std::string sevens = text::trim(text::repeat("1101000 ", 8));
		for(const std::string& refused : Strings{"0b110100001, 0b1101000", "0b110100001, 0b110100011010001", "0b110 101",
			"0b, 0b01101000", sevens}) {
			isRefused(test, "binary", refused, "this is not valid binary");
		}
	}

	void groupsBackToFront(testCase& test) {
		const auto isRead = [&test](const std::string& label, const std::string& dump, const std::string& bytes) {
			test.same(label + ", told", encodedText::detect(dump), "hex");
			test.same(label, encodedText::decode(dump, "hex"), bytes);
		};
		const std::string row = "00000000: 6c6c6568 6f77206f 2c646c72 69687420  hello world, thi\n";
		isRead("xxd -e", row + "00000010: 73692073                             s is", "hello world, this is");
		isRead("a short group", row + "00000010: 73692073     0a21                    s is!.", "hello world, this is!\n");
		isRead("a row of a short group", row + "00000010:       73                             s", "hello world, this");
		isRead("nothing but a short group", "00000000:     6968                              hi", "hi");
		isRead("xxd -e -g2", "00000000: 6568 6c6c 0a6f                           hello.", "hello\n");
		isRead("a short group tells where the text does not",
			"00000000: 04030201     0605                          ......", "\x01\x02\x03\x04\x05\x06");
		isRead("xxd -g4", "00000000: 68656c6c 6f20776f  hello wo", "hello wo");
		isRead("a text that reads the same both ways", "00000000: 61626261  abba", "abba");
		isRead("a text that fits neither", "00000000: 68656c6c  ????", "hell");
		isRead("no text", "00000000: 68656c6c", "hell");
		test.same("digits with wide blanks are digits", encodedText::decode("abcd:     beef", "hex"), "\xab\xcd\xbe\xef");
	}

	const testGroup GROUP("decode", {{"offsets of six digits", sixDigitOffsets}, {"rows missing from a dump", missingRows},
		{"decimal offsets", decimalOffsets}, {"bytes of one hex digit", singleDigits}, {"numbers of bits", prefixedBits},
		{"groups written back to front", groupsBackToFront}});
}
