// ft diff of INI, .env and YAML files: which spellings of a setting are one value, and which are two.
#include "testCase.h"

namespace {
	struct pairOfFiles {
		std::string what;
		std::string left;
		std::string right;
		// What the answer says of two files that differ.
		std::string change = "";
	};

	programAnswer compared(testCase& test, const std::string& extension, const pairOfFiles& files) {
		test.write("one" + extension, files.left);
		test.write("two" + extension, files.right);
		return test.ft({"diff", "one" + extension, "two" + extension});
	}

	void areTheSame(testCase& test, const std::string& extension, const std::vector<pairOfFiles>& pairs) {
		for(const pairOfFiles& files : pairs) {
			test.answers("the same: " + files.what, compared(test, extension, files), 0, "hold the same");
		}
	}

	void differ(testCase& test, const std::string& extension, const std::vector<pairOfFiles>& pairs) {
		for(const pairOfFiles& files : pairs) {
			const programAnswer answer = compared(test, extension, files);
			test.answers("a difference: " + files.what, answer, 0, files.change);
			test.check("not called the same: " + files.what, !answer.says("hold the same"), answer.output);
		}
	}

	void iniSections(testCase& test) {
		differ(test, ".ini", {
			{"a key with a dot against a section with one", "[mail]\nsmtp.port=25\n", "[mail.smtp]\nport=25\n",
				"only in one.ini: [mail] smtp.port: \"25\"\n  only in two.ini: [mail.smtp] port: \"25\""},
			{"a dotted name outside the sections", "session.timeout=5\n", "[session]\ntimeout=5\n",
				"only in one.ini: session.timeout: \"5\"\n  only in two.ini: [session] timeout: \"5\""},
			{"a list outside the sections and a dotted name", "a[b]=1\n", "a.b=1\n", "only in one.ini: [a] b"},
		});
		areTheSame(test, ".ini", {{"a list and a section, which PHP reads as one array", "a[b]=1\n", "[a]\nb=1\n"}});
	}

	void iniQuotes(testCase& test) {
		differ(test, ".ini", {
			{"a ; inside single quotes", "dsn='host=a;port=1'\n", "dsn='host=a;port=2'\n",
				R"(changed dsn: "host=a;port=1" -> "host=a;port=2")"},
			{"a ; inside quotes in the middle of a value", "dsn=mysql:\"a;port=1\"\n", "dsn=mysql:\"a;port=2\"\n",
				"changed dsn"},
			{"text joined to a quoted one", "a=\"x\" \"y;1\"\n", "a=\"x\" \"y;2\"\n", "changed a"},
			{"a variable that single quotes keep", "a='${HOME}'\n", "a=\"${HOME}\"\n",
				R"(changed a: "\\${HOME}" -> "${HOME}")"},
			{"two backslashes, which are one in double quotes", "a='x\\\\y'\n", "a=\"x\\\\y\"\n", "changed a"},
		});
		areTheSame(test, ".ini", {
			{"single quotes and none", "a='x'\n", "a=x\n"},
			{"a comment with quotes of its own", "a=\"x\" ; say \"hi\"\nb='y' ; it's\n", "a=x\nb=\"y\"\n"},
			{"an escaped quote", "a=\"x\\\"y\"\n", "a='x\"y'\n"},
			{"a dollar kept by a backslash and by single quotes", "a=\"\\${HOME}\"\n", "a='${HOME}'\n"},
		});
	}

	void lostValues(testCase& test) {
		differ(test, ".ini", {
			{"a repeated key beside a line that starts with #", "#note = old\nextension=curl\nextension=gd\n",
				"#note = old\nextension=mysqli\nextension=gd\n", "+extension=mysqli"},
			{"a section opened again", "[a]\nx=1\n[a]\ny=2\n", "[a]\nx=3\n[a]\ny=2\n", "+x=3"},
			{"a list in place of a value", "a=1\na[]=2\n", "a=3\na[]=2\n", "+a=3"},
			{"a list key given twice", "a[k]=1\na[k]=2\n", "a[k]=3\na[k]=2\n", "+a[k]=3"},
		});
		areTheSame(test, ".ini", {{"a list in a section", "[s]\na[]=1\na[]=2\nb=1\n", "[s]\nb=1\na[]=1\na[]=2\n"}});
		differ(test, ".env", {{"a repeated key", "A=1\nB=1\nA=2\n", "A=3\nB=1\nA=2\n", "+A=3"}});
	}

	void envValues(testCase& test) {
		differ(test, ".env", {
			{"a dollar kept by a backslash", "PASS=\"ab\\$HOME\"\n", "PASS=\"ab$HOME\"\n",
				R"(changed PASS: "ab\$HOME" -> "ab$HOME")"},
			{"a dollar kept by single quotes", "PASS='ab$HOME'\n", "PASS=\"ab$HOME\"\n",
				R"(changed PASS: "ab\$HOME" -> "ab$HOME")"},
			{"one of two dollars kept", "A=\"\\$B$C\"\n", "A=\"$B\\$C\"\n", R"(changed A: "\$B$C" -> "$B\$C")"},
			{"a command kept by single quotes", "A='`id`'\n", "A=\"`id`\"\n", "changed A"},
			{"a line break written in double quotes", "KEY=\"a\\nb\"\n", "KEY='a\\nb'\n",
				R"(changed KEY: "a\nb" -> "a\\nb")"},
		});
		areTheSame(test, ".env", {
			{"a dollar kept in two ways", "PASS=\"ab\\$HOME\"\n", "PASS='ab$HOME'\n"},
			{"a variable with quotes and without", "A=$HOME/x\n", "A=\"$HOME/x\" # mine\n"},
			{"the same line break, moved", "A=1\nKEY=\"a\\nb\"\n", "KEY=\"a\\nb\"\nA=1\n"},
			{"an escaped quote", "A=\"x\\\"y\"\n", "A='x\"y'\n"},
			{"a tab", "A='x\ty'\n", "A=\"x\ty\"\n"},
		});
	}

	void yamlNulls(testCase& test) {
		areTheSame(test, ".yml", {{"~ and null", "a: ~\n", "a: null\n"}, {"null and nothing", "a: NULL\n", "a:\n"},
			{"the same in a flow map", "a: {b: , c: [Null]}\n", "a: {b: null, c: [~]}\n"}});
		differ(test, ".yml", {{"null in quotes", "a: null\n", "a: \"null\"\n", "changed a: null -> \"null\""},
			{"null in quotes in a flow list", "a: [~]\n", "a: ['~']\n", "changed a[0]: null -> \"~\""}});
	}

	void yamlFinalBlankLines(testCase& test) {
		differ(test, ".yml", {
			{"one blank line kept and two", "a: |+\n\nb: 1\n", "a: |+\n\n\nb: 1\n", R"(changed a: "\n" -> "\n\n")"},
			{"text at the end of the file", "b: 1\na: |+\n  x\n", "a: |+\n  x\n\nb: 1\n",
				R"(changed a: "x\n" -> "x\n\n")"},
			{"folded text at the end of the file", "a: >+\n  x\n\n", "a: >+\n  x\n# end\n", R"("x\n\n" -> "x\n")"},
		});
		areTheSame(test, ".yml", {
			{"a block of blank lines not kept", "a: |\n\nb: 1\n", "a: \"\"\nb: 1\n"},
			{"kept text at the end and before a key", "b: 1\na: |+\n  x\n\n", "a: |+\n  x\n\nb: 1\n"},
		});
	}

	void bytesOfNoCharacter(testCase& test) {
		differ(test, ".ini", {{"Latin-1 values", "name=\xE9\n", "name=\xE8\n", "+name=\xE8"}});
		differ(test, ".yml", {{"Latin-1 values", "name: \xE9\n", "name: \xE8\n", "+name: \xE8"},
			{"Latin-1 keys", "k\xE9: 1\nk\xE8: 2\n", "k\xE8: 2\nk\xE9: 1\n", "+k\xE9: 1"}});
	}

	void changedComments(testCase& test) {
		const programAnswer answer = compared(test, ".ini", {"comments", "; note one\na=1\n", "; note two\na=1\n"});
		test.answers("a changed comment is not called formatting", answer, 0,
			"hold the same INI data; only formatting, quotes, comments or key order differ");
		test.check("and is shown", answer.says("+; note two"), answer.output);
	}

	const testGroup GROUP("unit", {{"diff of ini sections and dotted names", iniSections},
		{"diff of quotes in ini files", iniQuotes}, {"diff of values a later one hides", lostValues},
		{"diff of quotes in .env files", envValues}, {"diff of YAML nulls", yamlNulls},
		{"diff of blank lines YAML keeps", yamlFinalBlankLines}, {"diff of settings not in UTF-8", bytesOfNoCharacter},
		{"diff of changed comments", changedComments}});
}
