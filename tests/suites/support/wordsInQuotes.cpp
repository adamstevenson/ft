// What a shell expands inside double quotes and right before a quote, and wildcards below a folder whose own name holds
// one.
#include "shellWords.h"
#include "testCase.h"

#include <utility>
#include <vector>

namespace {
	using syntaxOfLine = std::vector<std::pair<std::string, std::string>>;

	void hasSyntax(testCase& test, const syntaxOfLine& lines) {
		for(const auto& [line, syntax] : lines) {
			test.same("the shell syntax in " + line, shellWords::of(line).syntax, syntax);
		}
	}

	void arePlain(testCase& test, const std::vector<std::pair<std::string, Strings>>& lines) {
		for(const auto& [line, words] : lines) {
			const shellWords found = shellWords::of(line);
			test.same("nothing in the way in " + line, found.problem(), "");
			test.same("the words of " + line, found.words, words);
		}
	}

	void expandedInQuotes(testCase& test) {
		hasSyntax(test, {{R"(ls "$HOME/x")", "$"}, {R"(ls "${HOME}")", "$"}, {R"re(echo "on $(date)")re", "$"},
			{R"(echo "$1")", "$"}, {R"(echo "$?")", "$"}, {R"(echo "on `date`")", "`"}, {R"(echo 'a'"$b")", "$"},
			{R"(echo "\\$b")", "$"}, {R"(echo "$b" | sort)", "$"}, {R"(echo a | sort "$b")", "|"}});
	}

	void plainInQuotes(testCase& test) {
		arePlain(test, {{R"(echo '$HOME `date` $(date)')", {"echo", "$HOME `date` $(date)"}},
			{R"(echo "\$HOME \`date\`")", {"echo", "$HOME `date`"}}, {R"(grep "a$" x)", {"grep", "a$", "x"}},
			{R"(grep 'a$' x)", {"grep", "a$", "x"}}, {R"(echo "5 $ or 5$, a$'b'")", {"echo", "5 $ or 5$, a$'b'"}},
			{R"(echo "a|b;c&&d>e<f")", {"echo", "a|b;c&&d>e<f"}}, {"echo \"a\nb\"", {"echo", "a\nb"}}});
	}

	void verbatimInQuotes(testCase& test) {
		const Strings verbatim = {"--format="};
		test.check("a word that is taken verbatim is so in quotes too",
			shellWords::of(R"(log "--format=$x `y`")", verbatim).isPlain());
		test.same("and the word after it is not", shellWords::of(R"(log "--format=$x" "$y")", verbatim).syntax, "$");
	}

	void dollarBeforeQuote(testCase& test) {
		hasSyntax(test, {{R"(printf $'a\tb')", "$"}, {R"(echo $"hello")", "$"}, {R"(echo a$'b')", "$"}});
		arePlain(test, {{R"(echo \$'x')", {"echo", "$x"}}, {R"(echo '$''x')", {"echo", "$x"}}, {"echo a$", {"echo", "a$"}}});
	}

	void wildcardInFolderName(testCase& test) {
		const shellWords line = shellWords::of("sort *.txt");
		for(const std::string folder : {"app[1]", "a*b", "a?b", "a\\b", "plain"}) {
			test.write(folder + "/one.txt", "");
			test.same("a shell in " + folder + " expands *.txt", line.expandedIn(test.pathOf(folder)), "*.txt");
		}
		test.write("few/one.md", "");
		test.write("fewer/one.txt", "");
		test.same("a wildcard in the folder's name stands for itself", line.expandedIn(test.pathOf("few*")), "");
		test.same("a word no file matches stays as it is", line.expandedIn(test.pathOf("few")), "");
	}

	const testGroup GROUP("support", {{"expansions inside double quotes", expandedInQuotes},
		{"what quotes keep plain", plainInQuotes}, {"verbatim words in quotes", verbatimInQuotes},
		{"a $ before a quote", dollarBeforeQuote}, {"wildcards below a folder named with one", wildcardInFolderName}});
}
