#include "bracedBlocks.h"
#include "fileFormats.h"
#include "lineStyles.h"

// Languages whose files are run as they are.
namespace {
	// The word that ends a here-document. In quotes it may hold any character.
	const std::string SHELL_HEREDOC =
		R"re(~\G(?<!<)<<-?[ \t]*(?|'([^']+)'|"([^"]+)"|\\?([A-Za-z_!%@+][^\s'"|&;<>()`$\\]*+))~)re";
	const std::string PERL_HEREDOC = R"re(~\G<<\x7E?(?|'([^']+)'|"([^"]+)"|([A-Za-z_]\w*))~)re";
	// Ruby also adds to a list with <<, so a word in quotes without a sign before it counts only where it could be a
	// name.
	const std::string RUBY_HEREDOC = R"re(~\G(?<![\d)\]])(?<![\d)\]]\s)<<)re"
		R"re((?|[-\x7E]'([^']+)'|[-\x7E]"([^"]+)"|[-\x7E]`([^`]+)`)re"
		R"re(|(?='[\w-]+'|"[\w-]+"|`[\w-]+`)['"`]([A-Za-z_][\w-]*)|[-\x7E]([A-Za-z_]\w*))re"
		R"re(|(?<!\w<<)([A-Z_][A-Z0-9_]*+)(?!\w))~)re";

	class phpFormat : public fileFormat {
	public:
		Strings extensions() const override { return {"php", "class", "phtml"}; }
		std::string shebang() const override { return "~php~i"; }
		bool isBegunBy(std::string_view text) const override { return text.starts_with("<?php"); }
		bool isProgram() const override { return true; }

		const blockStyle& blocks() const override {
			static const bracedBlocks braces({.lineComments = {"//", "#"}, .longQuotes = "\"'`",
				.heredoc = R"re(~\G<<<\s*['"]?(\w+)['"]?\s*$~)re", .hasPlainUrls = true, .isInPages = true});
			return braces;
		}

		const syntaxCheck& syntax() const override {
			// display_errors is forced on: with it off, php -l prints only "Errors parsing <file>", without the line or reason.
			static const checkerProgram lint({.command = {"php", "-d", "display_errors=1", "-l"}});
			return lint;
		}

	protected:
		std::string declaration() const override {
			return R"(^\s*(?:(?:abstract|final|readonly|public|protected|private|static)\s+)*)"
				R"((?:(?:function\s+&?|(?:class|interface|trait|enum)\s+){name}(?!\w)|const\s+(?:[\w\\|?]+\s+)?{name}\s*=))";
		}
	};

	class javascriptFormat : public fileFormat {
	public:
		Strings extensions() const override { return {"js", "mjs", "cjs"}; }
		std::string shebang() const override { return "~\\bnode\\b~"; }
		bool isProgram() const override { return true; }

		const blockStyle& blocks() const override {
			static const bracedBlocks braces({.isJavascript = true});
			return braces;
		}

		const syntaxCheck& syntax() const override {
			// It cannot read the tags that React projects write in .js files too: <name or <> where a value belongs.
			static const checkerProgram check({.command = {"node", "--check"},
				.unread = "~<[A-Za-z_$>].*\\n\\s*\\^+\\s+SyntaxError: Unexpected token '<'~", .tellingLines = 4});
			return check;
		}

		scriptRunner runner() const override {
			return {"node", "-e", R"re(~\bconsole\.(log|error)\s*\(|\brequire\s*\(\s*['"]|\bprocess\.(argv|env|exit|stdout)\b)re"
				R"re(|^\s*(const|let)\s+\w+\s*=~m)re"};
		}

	protected:
		std::string nameShape() const override { return "[\\w$]+"; }

		std::string declaration() const override {
			const std::string modifier =
				R"re((?:public|private|protected|static|readonly|abstract|override|async|get|set)\s+)re";
			return R"re(^\s*(?:export\s+)?(?:default\s+)?(?:declare\s+)?(?:abstract\s+)?(?:async\s+)?)re"
				R"re((?:function\s*\*?\s*|(?:class|interface|(?:const\s+)?enum|type|namespace|const|let|var)\s+))re"
				R"re({name}(?![\w$]))re"
				// A method: its line ends in the { of its body, which a call's line does only behind a function it is given.
				R"re(|^\s*(?:)re" + modifier + R"re()*[*#]?)re"
				R"re((?!(?:if|for|while|switch|catch|function|return|with)\b){name}\s*(?:<[^>]*>)?)re"
				R"re(\((?:(?!\bfunction\b|=>).)*\)\s*(?::[^;=]+)?\{\s*$)re"
				// One whose parameters go on below its line, told from a call by its modifier or its name.
				R"re(|^\s*(?:(?:)re" + modifier + R"re()+[*#]?|(?=constructor\b)))re"
				R"re({name}\s*(?:<[^>]*>)?\((?:.*[,(])?\s*$)re"
				// A function given to a name: foo: function(, exports.foo = (a) =>, private foo: Type = async (a) =>.
				// The default: of a switch may stand before such a line.
				R"re(|^\s*(?!default\s*:\s*[\w$.]+\s*=(?![=>]))(?:)re" + modifier
				+ R"re()*#?(?:[\w$]+\.)*["']?{name}["']?)re"
				R"re(\s*(?:[:=]|:(?:[^=]|=>)*=(?![=>]))\s*(?:async\s+)?(?:function\b|\([^()]*\)\s*(?::[^=]+)?=>))re"
				R"re(|^\s*(?:)re" + modifier + R"re()+#?{name}\s*(?::(?:[^=]|=>)*)?)re"
				R"re(=\s*(?:async\s+)?\((?:[^()]*,)?\s*$)re";
		}

		// const {read} = require('fs') declares names too, in a form no one name can be looked up by.
		std::string outlined() const override {
			return fileFormat::outlined() + R"(|^\s*(?:export\s+)?(?:const|let|var)\s|^\s*export\s+default\b)";
		}
	};

	// node cannot check it: it takes no types and no tags.
	class typescriptFormat : public javascriptFormat {
	public:
		Strings extensions() const override { return {"ts", "tsx", "mts", "cts", "jsx"}; }
		std::string shebang() const override { return "~\\b(?:deno|bun|tsx|ts-node)\\b~"; }
		const syntaxCheck& syntax() const override { return fileFormat::syntax(); }
		scriptRunner runner() const override { return {}; }
	};

	class pythonFormat : public fileFormat {
	public:
		Strings extensions() const override { return {"py", "pyi", "pyw"}; }
		std::string shebang() const override { return "~\\bpython~"; }
		bool isProgram() const override { return true; }

		const blockStyle& blocks() const override {
			static const indentedBlocks indented(codeLexis{.lineComments = {"#"}, .hasBlockComments = false, .quotes = "\"'",
				.longQuotes = "", .hasTripleQuotes = true});
			return indented;
		}

		const syntaxCheck& syntax() const override {
			// Validates without writing bytecode or running the module; a wrong indent is a SyntaxError too.
			static const checkerProgram parser({
				// From bytes, so that it reads a byte order mark and a coding line as an import does.
				.command = {"python3", "-I", "-W", "ignore", "-c", "import sys\n"
					"try:\n"
					"    compile(open(sys.argv[1], 'rb').read(), sys.argv[1], 'exec', dont_inherit=True)\n"
					"except SyntaxError as error:\n"
					"    sys.stderr.write('%s: %s (line %s)' % (type(error).__name__, error.msg, error.lineno))\n"
					"    sys.exit(1)\n"},
				.label = "invalid Python: ",
				.foreign = "~\\bpython2~",
			});
			return parser;
		}

		scriptRunner runner() const override {
			return {"python3", "-c", R"re(~^\s*(import\s+\w+|from\s+[\w.]+\s+import\b|def\s+\w+\s*\(|print\s*\()~m)re"};
		}

	protected:
		std::string declaration() const override {
			return R"(^\s*(?:async\s+)?(?:def|class)\s+{name}(?!\w)|^{name}\s*(?::[^=]+)?=(?!=))";
		}

		std::string outlined() const override { return R"(^\s*(?:async\s+)?(?:def|class)\s)"; }
	};

	class shellFormat : public fileFormat {
	public:
		Strings extensions() const override {
			return {"sh", "bash", "bashrc", "bash_profile", "bash_aliases", "profile"};
		}

		std::string shebang() const override { return "~\\b(?:ba|da)?sh\\b~"; }
		bool isProgram() const override { return true; }

		const blockStyle& blocks() const override {
			static const bracedBlocks braces({.lineComments = {"#"}, .hasBlockComments = false, .longQuotes = "\"'`",
				.rawQuotes = "'", .heredoc = SHELL_HEREDOC, .indentedHeredocs = "-",
				.carriers = "\\", .isShell = true});
			return braces;
		}

		const syntaxCheck& syntax() const override {
			// A script may turn extglob on for itself, which a check that runs nothing cannot see. With it on, !( ... )
			// is a file name pattern and no longer a negated subshell, so only what fails both ways is refused. With -p
			// bash does not run the file that BASH_ENV names.
			static const checkerProgram check({
				.command = {"bash", "-p", "-c", "bash -O extglob -n \"$0\" 2>/dev/null || bash -n \"$0\""},
				.label = "invalid shell script: ",
				// Any other program than those shebang() names.
				.foreign = "~^(?!.*\\b(?:ba|da)?sh\\b)~",
			});
			return check;
		}

	protected:
		std::string nameShape() const override { return "[\\w:.-]+"; }

		std::string declaration() const override {
			return R"(^\s*(?:function\s+{name}(?![\w-])|{name}\s*\(\s*\)))";
		}
	};

	// Its short loops and glob patterns are errors to bash.
	class zshFormat : public shellFormat {
	public:
		Strings extensions() const override { return {"zsh", "zshrc", "zshenv", "zprofile", "zlogin", "zlogout"}; }
		std::string shebang() const override { return "~\\bzsh\\b~"; }

		const syntaxCheck& syntax() const override {
			static const checkerProgram check({
				.command = {"zsh", "-f", "-n"},
				.label = "invalid zsh script: ",
				.foreign = "~\\b(?:ba|da|k|fi)?sh\\b~",
			});
			return check;
		}
	};

	class kshFormat : public shellFormat {
	public:
		Strings extensions() const override { return {"ksh"}; }
		std::string shebang() const override { return "~\\bksh\\b~"; }

		const syntaxCheck& syntax() const override {
			static const checkerProgram check({
				.command = {"ksh", "-n"},
				.label = "invalid ksh script: ",
				.foreign = "~\\b(?:ba|da|z|fi)?sh\\b~",
			});
			return check;
		}
	};

	class rubyFormat : public fileFormat {
	public:
		Strings extensions() const override { return {"rb", "rake", "gemspec", "ru"}; }
		std::string pathPattern() const override { return "~(?:^|/)(?:Gemfile|Rakefile|Vagrantfile|Podfile)$~"; }
		std::string shebang() const override { return "~\\bruby\\b~"; }
		bool isProgram() const override { return true; }
		scriptRunner runner() const override { return {.program = "ruby"}; }

		const blockStyle& blocks() const override {
			// Without its quotes: a lone one in a /pattern/ or a %w() would seem to open a text. A << before a word in
			// capitals shifts when a number or a bracket stands before it, or a name without a blank, as in items<<ONE.
			static const endedBlocks ended("#", {.lineComments = {"#"}, .hasBlockComments = false, .quotes = "",
				.heredoc = RUBY_HEREDOC, .indentedHeredocs = "-~"});
			return ended;
		}

	protected:
		std::string nameShape() const override { return "\\w+[?!=]?"; }

		std::string declaration() const override {
			return R"(^\s*(?:class|module)\s+(?:\w+::)*{name}(?!\w))"
				R"(|^\s*(?:(?:private|protected|public|private_class_method)\s+)?def\s+(?:self\.)?{name}(?!\w))"
				R"(|^\s*{name}\s*=\s*(?:Struct|Class|Data)\.)";
		}
	};

	class luaFormat : public fileFormat {
	public:
		Strings extensions() const override { return {"lua"}; }
		std::string shebang() const override { return "~\\blua~"; }
		bool isProgram() const override { return true; }
		scriptRunner runner() const override { return {.program = "lua"}; }

		const blockStyle& blocks() const override {
			static const endedBlocks ended("--", {.lineComments = {}, .hasBlockComments = false, .quotes = "\"'",
				.longQuotes = "", .rawTextAt = rawText::ofLua});
			return ended;
		}

	protected:
		std::string declaration() const override {
			return R"(^\s*(?:local\s+)?function\s+(?:\w+[.:])*{name}(?!\w))"
				R"(|^\s*(?:local\s+)?(?:\w+[.:])*{name}\s*=\s*function\b)";
		}
	};

	// perl -c runs the BEGIN blocks of what it checks, so nothing here checks it.
	class perlFormat : public fileFormat {
	public:
		Strings extensions() const override { return {"pl", "pm"}; }
		std::string shebang() const override { return "~\\bperl\\b~"; }
		bool isProgram() const override { return true; }

		const blockStyle& blocks() const override {
			static const bracedBlocks braces({.lineComments = {"#"}, .hasBlockComments = false, .longQuotes = "\"'`",
				.heredoc = PERL_HEREDOC, .indentedHeredocs = "~", .isPerl = true});
			return braces;
		}

	protected:
		std::string declaration() const override {
			return R"(^\s*sub\s+{name}(?!\w)|^\s*package\s+(?:\w+::)*{name}(?!\w))";
		}
	};
}

void formatKinds::addScripts(fileFormats::list& formats) {
	formats.push_back(std::make_unique<phpFormat>());
	formats.push_back(std::make_unique<javascriptFormat>());
	formats.push_back(std::make_unique<typescriptFormat>());
	formats.push_back(std::make_unique<pythonFormat>());
	formats.push_back(std::make_unique<shellFormat>());
	formats.push_back(std::make_unique<zshFormat>());
	formats.push_back(std::make_unique<kshFormat>());
	formats.push_back(std::make_unique<rubyFormat>());
	formats.push_back(std::make_unique<luaFormat>());
	formats.push_back(std::make_unique<perlFormat>());
}
