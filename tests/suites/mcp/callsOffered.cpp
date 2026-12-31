// The ready call ft_exec answers a program with: one that does the same, or the tool's name alone.
#include "basedCalls.h"

namespace {
	using reply = mcpClient::reply;
	using callOfLine = std::vector<std::pair<std::string, std::string>>;

	void areOffered(testCase& test, const callOfLine& calls) {
		for(const auto& [line, call] : calls) {
			const reply run = basedCalls::callInBase("ft_exec", {{"command", line}});
			test.check("ft_exec answers " + line + " with " + call,
				run.isError && text::endsWith(run.text, "has an ft tool: use " + call), run.text);
		}
	}

	// In grep's basic patterns a $, a ^ or a * is itself where a PCRE has an anchor or a repeat.
	void literalAnchors(testCase& test) {
		areOffered(test, {{"grep -rn '$user->save' src", "ft_grep"}, {"grep 'a$b' x.log", "ft_grep"},
			{"grep 'a^b' x.log", "ft_grep"}, {"grep '^^a' x.log", "ft_grep"}, {"grep '*a' x.log", "ft_grep"},
			{"grep '^*a' x.log", "ft_grep"}, {R"(grep 'a\\$b' x.log)", "ft_grep"}, {"grep '[^a]^b' x.log", "ft_grep"}});
	}

	void sureAnchors(testCase& test) {
		areOffered(test, {{"grep '^a.*b$' x.log", R"(ft_grep pattern="^a.*b$" files=["x.log"])"},
			{"grep '^[^a]b' x.log", R"(ft_grep pattern="^[^a]b" files=["x.log"])"},
			{"grep '[]$^]b' x.log", R"(ft_grep pattern="[]$^]b" files=["x.log"])"},
			{"grep '[[:digit:]^]b' x.log", R"(ft_grep pattern="[[:digit:]^]b" files=["x.log"])"},
			{R"(grep 'a\$b\^c' x.log)", R"(ft_grep pattern="a\\$b\\^c" files=["x.log"])"},
			{"grep -F '$user->save' x.log", R"(ft_grep pattern="$user->save" files=["x.log"] fixed=true)"},
			{"grep -P 'a(?=$)' x.log", R"re(ft_grep pattern="a(?=$)" files=["x.log"])re"}});
	}

	void repeatedOptions(testCase& test) {
		areOffered(test, {
			{"grep -r --include='*.php' --include='*.js' a src",
				R"(ft_grep pattern="a" files=["src"] recursive=true include="*.php,*.js")"},
			{"grep -r --include='*.php' --include='*.php' a src",
				R"(ft_grep pattern="a" files=["src"] recursive=true include="*.php")"},
			{"grep -rR -C 2 -C 2 a src", R"(ft_grep pattern="a" files=["src"] recursive=true context=2)"},
			{"grep -C 2 -C 3 a x.log", "ft_grep"}, {"find . -name 'a*' -name '*b'", "ft_find"},
			{"find . -size +1k -size -9k", "ft_find"}, {"ls -tS", "ft_ls"}, {"ps -p 1 -p 2", "ft_ps"}});
	}

	void wordMarks(testCase& test) {
		areOffered(test, {{R"(grep -E '\<save\>' x.log)", "ft_grep"}, {R"(grep -nE 'save\>' x.log)", "ft_grep"},
			{R"(grep -E 'a\\<b' x.log)", R"(ft_grep pattern="a\\\\<b" files=["x.log"])"},
			{R"(grep -E '<a>|\bb' x.log)", R"(ft_grep pattern="<a>|\\bb" files=["x.log"])"},
			{R"(grep -F '\<a' x.log)", R"(ft_grep pattern="\\<a" files=["x.log"] fixed=true)"}});
	}

	const testGroup GROUP("mcp", {{"anchors a basic pattern takes for text", literalAnchors},
		{"anchors that mean the same", sureAnchors}, {"options given twice", repeatedOptions},
		{"word marks of an extended pattern", wordMarks}});
}
