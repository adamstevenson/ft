// The blanks around a text are a part of it in the formats that are text themselves.
#include "encodedText.h"
#include "testCase.h"

namespace {
	void blanksAreContent(testCase& test) {
		const auto isRead = [&test](const std::string& format, const std::string& written, const std::string& plain) {
			test.same(format + " keeps the blanks of '" + written + "'", encodedText::decode(written, format), plain);
		};
		isRead("qp", "  - caf=C3=A9\n  - tea=3D1\n", "  - caf\u00e9\n  - tea=1\n");
		isRead("html", "  if(a &lt; b)\n", "  if(a < b)\n");
		isRead("url", "  a%20b \n", "  a b \n");
		isRead("escapes", "  a\\tb \n", "  a\tb \n");
		isRead("mime", " =?utf-8?Q?a?= \n", " a \n");
		isRead("punycode", " xn--bcher-kva.example\n", " b\u00fccher.example\n");
		isRead("base64", "\n aGk= \n", "hi");
		isRead("hex", " 6869\n", "hi");
	}

	void blanksDoNotHideTheFormat(testCase& test) {
		test.write("mail.txt", "  caf=C3=A9\n");
		test.answers("a text with blanks around it is told",
			test.ft({"decode", "--file", "mail.txt", "--to", "out.txt"}), 0, "decoded qp (auto-detected): 8 bytes");
		test.same("and written with them", test.read("out.txt"), "  caf\u00e9\n");
		test.same("a long line of base64 is no soft break", encodedText::detect(text::repeat("aGVs", 20) + "aGU=\n"),
			"base64");
	}

	void quotesInAFile(testCase& test) {
		test.same("the quotes go with the blanks around them", encodedText::decode("\"a\\n\"\n", "escapes"), "a\n");
		test.same("so do those around the names of characters",
			encodedText::decode(" U+0048 U+0069\n", "escapes"), "Hi");
	}

	void escapesComeBack(testCase& test) {
		for(const std::string& plain : Strings{"  hi ", "\"hi\"", "'hi'", " \"hi\" ", "U+0048", " U+0048, U+0049",
			"\"a\" b\"", "\"", "say \"hi\"", "U+0048 is H", "\"a\\\"", "\n\"hi\"\n"}) {
			const std::string written = encodedText::encode(plain, "escapes");
			test.same("comes back: " + plain, encodedText::decode(written, "escapes"), plain);
		}
		test.same("quotes within a text stay readable", encodedText::encode("say \"hi\"", "escapes"), "say \"hi\"");
		test.same("one quote is enough to tell", encodedText::encode("\"hi\"", "escapes"), "\\\"hi\"");
		test.same("and one letter", encodedText::encode("U+0048", "escapes"), "\\x55+0048");
	}

	const testGroup GROUP("decode", {{"blanks are content", blanksAreContent},
		{"blanks do not hide the format", blanksDoNotHideTheFormat}, {"quotes in a file", quotesInAFile},
		{"escapes come back", escapesComeBack}});
}
