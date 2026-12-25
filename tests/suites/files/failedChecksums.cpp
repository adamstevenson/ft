// The exit code of a checksum that does not hold, and the names of files that are all identical.
#include "hash.h"
#include "mcpClient.h"
#include "testCase.h"

#include <unistd.h>

namespace {
	void failedManifest(testCase& test) {
		test.write("sums/a", "a\n");
		const std::string right = hash::ofText("a\n", "sha256");
		test.write("sums/good", right + "  a\n");
		test.write("sums/bad", std::string(64, '0') + "  a\n");
		test.write("sums/short", right + "  a\n" + right + "  gone\n");
		test.answers("a manifest that holds exits 0", test.ft({"hash", "--check", "sums/good"}), 0, "all OK");
		test.answers("one with another digest exits 2", test.ft({"hash", "--check", "sums/bad"}), 2, "1 FAILED");
		test.answers("one with a missing file too", test.ft({"hash", "--check", "sums/short"}), 2, "1 OK, 1 MISSING");
	}

	void failedDigest(testCase& test) {
		test.write("a", "a\n");
		test.write("b", "b\n");
		const std::string other = std::string(64, '0');
		test.answers("a file without the digest exits 2", test.ft({"hash", "--check", other, "a"}), 2, "FAILED");
		test.answers("several without it do", test.ft({"hash", "--check", other, "a", "b"}), 2, "none of 2 files");
		test.answers("a text without it does", test.ft({"hash", "--check", other, "--text", "a"}), 2, "FAILED");
		test.answers("one of several with it is a match",
			test.ft({"hash", "--check", hash::ofText("b\n", "sha256"), "a", "b"}), 0, "1 of 2 files: b");
	}

	void answerOverMcp(testCase& test) {
		test.write("a", "a\n");
		test.write("bad", std::string(64, '0') + "  a\n");
		const mcpClient::reply answer = mcpClient::callAlone("ft_hash",
			Json::object({{"base", test.folder()}, {"check", "bad"}}));
		test.check("a failed check is an answer of the server and no error",
			!answer.isError && answer.says("1 FAILED") && answer.says("a: FAILED"), answer.text);
	}

	void allIdentical(testCase& test) {
		test.write("same/x", "hello\n");
		test.write("same/y", "hello\n");
		if(::link("same/x", "same/z") != 0) test.stop("cannot link same/z");
		const programAnswer answer = test.ft({"hash", "--compare", "same"});
		test.answers("files that are all identical are named with their size", answer, 0,
			"6 bytes): same/x, same/y, same/z");
		test.answers("and which are hard links is said", answer, 0, "same/x, same/z are hard links");
		test.write("apart/x", "1");
		test.write("apart/y", "2");
		test.check("files that all differ are in no group", !test.ft({"hash", "--compare", "apart"}).says("these"));
	}

	const testGroup GROUP("files", {{"a manifest that does not hold", failedManifest},
		{"a digest that no file has", failedDigest}, {"a failed check over MCP", answerOverMcp},
		{"names of files that are all identical", allIdentical}});
}
