#include "bracedBlocks.h"
#include "fileFormats.h"
#include "lineStyles.h"
#include "sqlCreate.h"

// Data and settings, and the statements that ask for them.
namespace {
	// ft_json is the map of a JSON file; an outline would list every key.
	class jsonFormat : public fileFormat {
	public:
		Strings extensions() const override { return {"json", "webmanifest", "geojson", "ipynb"}; }

		const blockStyle& blocks() const override {
			static const bracedBlocks braces({.lineComments = {}, .hasBlockComments = false, .quotes = "\"",
				.longQuotes = "", .carriers = ""});
			return braces;
		}

		const syntaxCheck& syntax() const override {
			static const jsonSyntax parser;
			return parser;
		}

	protected:
		std::string declaration() const override { return R"re(^\s*"{name}"\s*:)re"; }
		std::string outlined() const override { return ""; }
	};

	// The settings of editors, compilers and the like, whose JSON may hold comments.
	class commentedJsonFormat : public jsonFormat {
	public:
		Strings extensions() const override { return {"jsonc", "code-workspace", "code-snippets"}; }

		std::string narrowerPath() const override {
			return "~(?:^|/)(?:[jt]sconfig(?:[.-][^/]*)?|\\.?devcontainer|\\.vscode/[^/]+|\\.(?:eslint|babel)rc|babel\\.config"
				"|typedoc|api-extractor)\\.json$~i";
		}

		const blockStyle& blocks() const override {
			static const bracedBlocks braces({.quotes = "\"", .longQuotes = "", .carriers = ""});
			return braces;
		}

		const syntaxCheck& syntax() const override {
			static const commentedJsonSyntax parser;
			return parser;
		}
	};

	class yamlFormat : public fileFormat {
	public:
		Strings extensions() const override { return {"yaml", "yml"}; }

		const blockStyle& blocks() const override {
			static const indentedBlocks indented;
			return indented;
		}

	protected:
		std::string declaration() const override { return R"re(^\s*(?:-\s+)?["']?{name}["']?\s*:(?=\s|$))re"; }
		// The outermost keys, and those one level in that open a block.
		std::string outlined() const override {
			return R"re(^["']?[\w./-]+["']?\s*:(?=\s|$)|^ {2}["']?[\w./-]+["']?\s*:\s*$)re";
		}
	};

	// Settings as name = value lines, most often under [section] headers.
	class settingsFormat : public fileFormat {
	public:
		Strings extensions() const override {
			return {"ini", "cfg", "env", "properties", "editorconfig", "gitconfig", "desktop", "service", "socket", "timer",
				"mount", "target", "slice"};
		}

		std::string pathPattern() const override { return "~(?:^|/)\\.env\\.[^/]+$~"; }

		const blockStyle& blocks() const override {
			static const sectionBlocks sections("~^\\s*\\[~");
			return sections;
		}

	protected:
		std::string declaration() const override {
			return R"re(^\s*\[+\s*(?:[^\]]*[.\s"])?{name}"?\s*\]|^\s*(?:export\s+)?["']?{name}["']?\s*[=:])re";
		}

		// Sections only: the lines below them hold values, which may be secret.
		std::string outlined() const override { return R"(^\s*\[[^\]]+\])"; }
	};

	class tomlFormat : public settingsFormat {
	public:
		Strings extensions() const override { return {"toml"}; }
		std::string pathPattern() const override { return ""; }

		const blockStyle& blocks() const override {
			static const sectionBlocks sections("~^\\s*\\[{1,2}[\\w.\\s\"'-]+\\]{1,2}\\s*(?:#.*)?$~");
			return sections;
		}

		const syntaxCheck& syntax() const override {
			// A Python older than 3.11 has no tomllib and checks nothing.
			static const checkerProgram parser({
				.command = {"python3", "-I", "-c", "import sys\n"
					"try:\n"
					"    import tomllib\n"
					"except ImportError:\n"
					"    sys.exit(0)\n"
					"try:\n"
					"    tomllib.load(open(sys.argv[1], 'rb'))\n"
					"except ValueError as error:\n"
					"    sys.stderr.write(str(error))\n"
					"    sys.exit(1)\n"},
				.label = "invalid TOML: ",
			});
			return parser;
		}

	protected:
		std::string outlined() const override { return R"re(^\s*\[{1,2}[\w.\s"'-]+\]{1,2}\s*(?:#.*)?$)re"; }
	};

	class sqlFormat : public fileFormat {
	public:
		Strings extensions() const override { return {"sql"}; }

		const blockStyle& blocks() const override {
			static const statementBlocks statements;
			return statements;
		}

	protected:
		std::string declaration() const override {
			return R"re((?i)^\s*(?:create\s+)re" + sqlCreate::OPTIONS + R"re(|alter\s+))re"
				R"re((?:table|view|proc|procedure|function|trigger|event|index|type|sequence|database|schema)\s+)re"
				R"re((?:if\s+(?:not\s+)?exists\s+)?(?:[`"\[]?\w+[`"\]]?\.)?[`"\[]?{name}(?!\w))re";
		}
	};
}

void formatKinds::addData(fileFormats::list& formats) {
	formats.push_back(std::make_unique<jsonFormat>());
	formats.push_back(std::make_unique<commentedJsonFormat>());
	formats.push_back(std::make_unique<yamlFormat>());
	formats.push_back(std::make_unique<settingsFormat>());
	formats.push_back(std::make_unique<tomlFormat>());
	formats.push_back(std::make_unique<sqlFormat>());
}
