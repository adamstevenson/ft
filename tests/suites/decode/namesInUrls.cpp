// Punycode is for the names of hosts, not for what stands around them in a URL or an address.
#include "encodedText.h"
#include "testCase.h"

namespace {
	void onlyTheHost(testCase& test) {
		const auto isWritten = [&test](const std::string& plain, const std::string& encoded) {
			test.same("write " + plain, encodedText::encode(plain, "punycode"), encoded);
		};
		isWritten("https://m\u00fcller.de/stra\u00dfe?q=\u00fc", "https://xn--mller-kva.de/stra\u00dfe?q=\u00fc");
		isWritten("m\u00fcller.de/stra\u00dfe b\u00fccher.de", "xn--mller-kva.de/stra\u00dfe xn--bcher-kva.de");
		isWritten("m\u00fcller.de?\u00fc.\u00fc #\u00fc", "xn--mller-kva.de?\u00fc.\u00fc #\u00fc");
		isWritten("j\u00f6rg@m\u00fcller.de", "j\u00f6rg@xn--mller-kva.de");
		isWritten("ftp://j\u00f6rg.\u00fc:\u00e4@m\u00fcller.de:21/\u00fc",
			"ftp://j\u00f6rg.\u00fc:\u00e4@xn--mller-kva.de:21/\u00fc");
		isWritten("(http://m\u00fcller.de/\u00fc)", "(http://xn--mller-kva.de/\u00fc)");
		isWritten("//m\u00fcller.de//\u00fc", "//xn--mller-kva.de//\u00fc");
	}

	void otherDots(testCase& test) {
		for(const std::string dot : {"\u3002", "\uff0e", "\uff61"}) {
			test.same("a dot as " + dot,
				encodedText::encode("m\u00fcnchen" + dot + "de", "punycode"), "xn--mnchen-3ya.de");
		}
	}

	void manyLabels(testCase& test) {
		test.write("long.txt", text::repeat("a.", 1000000) + "\u00fc.de");
		const programAnswer answer = test.ft({"decode", "--encode", "--as", "punycode", "--to", "out.txt", "--file",
			"long.txt"});
		test.inTime("a name of many parts", answer, 10);
		test.check("is encoded", text::endsWith(test.read("out.txt"), "a.xn--tda.de"), answer.all());
	}

	const testGroup GROUP("decode", {{"only the host is encoded", onlyTheHost}, {"other dots", otherDots},
		{"names of many parts", manyLabels}});
}
