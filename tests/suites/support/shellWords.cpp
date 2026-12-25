// A path in a command that a person copies: quoted only when a shell would not take it for one word as it is.
#include "programAnswer.h"
#include "testCase.h"
#include "text.h"

namespace {
	void shownWords(testCase& test) {
		test.same("a plain path stays as it is", text::shellWord("/home/you/.local/bin/ft-mcp"), "/home/you/.local/bin/ft-mcp");
		test.same("nothing is an empty word", text::shellWord(""), "''");
		for(const std::string path : {"/own place/ft-mcp", "/it's here/ft-mcp", "/a$b;c/ft", "/caf\xC3\xA9/ft", "~/ft"}) {
			const programAnswer echoed = programAnswer::ofShell("printf %s " + text::shellWord(path));
			test.same("a shell reads " + path + " as one word", echoed.output, path);
		}
	}

	const testGroup GROUP("support", {{"words shown for a shell", shownWords}});
}
