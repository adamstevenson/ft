#include "bracedBlocks.h"
#include "fileFormats.h"
#include "lineStyles.h"
#include "tagBlocks.h"

// What a browser or a reader is shown: markup and styles.
namespace {
	// A tag up to the space before one of its attributes. A > inside a quoted value does not end the tag, and a <
	// outside one starts another.
	const std::string TAG_START = R"re(<(?:[^<>"']|"[^"]*"|'[^']*')*\s)re";

	class cssFormat : public fileFormat {
	public:
		Strings extensions() const override { return {"css"}; }

		const blockStyle& blocks() const override {
			static const bracedBlocks braces({.lineComments = {}, .quotes = "\"'", .longQuotes = "",
				.hasPlainUrls = true, .carriers = ","});
			return braces;
		}

	protected:
		// A selector that names it, a mixin or animation of the name, or a variable.
		std::string declaration() const override {
			return R"re(^\s*(?![@/*])[^{};"']*?(?:(?<![\w-])|(?=\W)){name}(?![\w-])[^{};]*(?:\{.*|,\s*)$)re"
				R"re(|^\s*@(?:-\w+-)?(?:mixin|function|keyframes|layer|container)\s+{name}(?![\w-]))re"
				R"re(|^\s*(?=--|[$@])(?:--|[$@])?{name}\s*:)re";
		}

		std::string outlined() const override {
			return R"(^(?![@/*}\s])[^{};]*(?:\{.*|,\s*)$)"
				R"(|^\s*@(?:-\w+-)?(?:media|supports|mixin|function|keyframes|layer|container|font-face)\b)";
		}
	};

	class scssFormat : public cssFormat {
	public:
		Strings extensions() const override { return {"scss", "less"}; }

		const blockStyle& blocks() const override {
			static const bracedBlocks braces({.quotes = "\"'", .longQuotes = "", .hasPlainUrls = true,
				.carriers = ","});
			return braces;
		}
	};

	class htmlFormat : public fileFormat {
	public:
		Strings extensions() const override { return {"html", "htm", "xhtml", "vue"}; }
		bool isBegunBy(std::string_view text) const override {
			return text::lower(text.substr(0, 14)) == "<!doctype html";
		}

		const blockStyle& blocks() const override {
			static const tagBlocks tags({
				.voids = {"area", "base", "br", "col", "embed", "hr", "img", "input", "link", "meta", "source", "track", "wbr"},
				.unclosed = {"p", "li", "dt", "dd", "tr", "td", "th", "option"},
				.raw = {"script", "style", "textarea", "title"},
			});
			return tags;
		}

	protected:
		std::string declaration() const override {
			return TAG_START + R"re((?:id|name)\s*=\s*["']?{name}(?![\w-])|^\s*<{name}(?=[\s>/]|$))re"
				R"re(|^\s*(?:export\s+)?(?:async\s+)?(?:function|class)\s+{name}(?!\w))re";
		}

		std::string outlined() const override {
			return R"(^\s*<(?:head|body|header|nav|main|section|article|aside|footer|form|table|dialog|script|style|template)"
				R"(|h[1-6])\b|^\s*(?:async\s+)?(?:function|class)\b|^\s*)" + TAG_START + R"(id\s*=)";
		}
	};

	class xmlFormat : public fileFormat {
	public:
		Strings extensions() const override { return {"xml", "svg", "xsd", "xsl", "xslt", "plist"}; }
		bool isBegunBy(std::string_view text) const override { return text.starts_with("<?xml"); }

		const blockStyle& blocks() const override {
			static const tagBlocks tags;
			return tags;
		}

		const syntaxCheck& syntax() const override {
			// It reads nothing the file refers to. An encoding it cannot read is no fault of the file's.
			static const checkerProgram parser({
				.command = {"python3", "-I", "-c", "import sys\n"
					"from xml.parsers import expat\n"
					"try:\n"
					"    expat.ParserCreate().ParseFile(open(sys.argv[1], 'rb'))\n"
					"except expat.ExpatError as error:\n"
					"    if error.code == 18: sys.exit(0)\n"
					"    sys.stderr.write(str(error))\n"
					"    sys.exit(1)\n"
					// LookupError for a name it does not know, ValueError for characters of several bytes.
					"except (LookupError, ValueError):\n"
					"    pass\n"},
				.label = "invalid XML: ",
			});
			return parser;
		}

	protected:
		std::string declaration() const override {
			return TAG_START + R"re((?:[\w.-]+:)?(?:id|name|key)\s*=\s*["']{name}["'])re"
				R"(|^\s*<(?:[\w.-]+:)?{name}(?=[\s>/]|$))";
		}

		// The outermost element and those that carry a name: a list of ten thousand items is no map.
		std::string outlined() const override {
			return R"(^<(?![/!?])|^\s*)" + TAG_START + R"((?:[\w.-]+:)?(?:id|name)\s*=)";
		}
	};

	class markdownFormat : public fileFormat {
	public:
		Strings extensions() const override { return {"md", "markdown"}; }
		bool hasFences() const override { return true; }

		const blockStyle& blocks() const override {
			static const sectionBlocks sections("~^#{1,6}\\s~", hasFences());
			return sections;
		}

	protected:
		std::string declaration() const override { return R"(^#{1,6}\s+(?:.*\W)?{name}(?!\w))"; }
		std::string outlined() const override { return R"(^#{1,6}\s)"; }
	};
}

void formatKinds::addPages(fileFormats::list& formats) {
	formats.push_back(std::make_unique<cssFormat>());
	formats.push_back(std::make_unique<scssFormat>());
	formats.push_back(std::make_unique<htmlFormat>());
	formats.push_back(std::make_unique<xmlFormat>());
	formats.push_back(std::make_unique<markdownFormat>());
}
