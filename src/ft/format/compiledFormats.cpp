#include "bracedBlocks.h"
#include "fileFormats.h"

// Languages a compiler turns into programs, all with their blocks in braces. No compiler is asked to check them: that
// takes the whole project.
namespace {
	const std::string ANNOTATIONS = R"re((?:@\w+(?:\([^)]*\))?\s+)*)re";
	const std::string MODIFIERS = R"((?:(?:public|protected|private|internal|static|final|abstract|sealed|partial|readonly)"
		R"(|open|override|virtual|async|data|inline|suspend|lateinit|fileprivate|mutating|indirect|annotation|inner|value)"
		R"(|actual|expect|operator|infix|tailrec|companion|convenience|required|unsafe|new|strictfp|export)\s+)*)";
	// The return type and what else stands before a function's name, which no statement starts with.
	const std::string TYPED = R"(^\s*(?:@\w+\s+)*(?!(?:return|else|if|for|while|switch|case|delete|new|throw|using|goto|do|catch)"
		R"(|await|yield|co_return|co_await|co_yield)\b)(?:\w[\w:<>,.?\[\]\x7E]*+[*&]*+\s++[*&]*+)+)";
	// <T extends Comparable<T>>, which may hold types of types.
	const std::string TYPE_PARAMETERS = R"(<(?:[^<>()]|<(?:[^<>()]|<[^<>()]*+>)*+>)*+>)";
	const std::string IS_NO_STATEMENT = R"((?!.*;\s*$))";

	class compiledFormat : public fileFormat {
	public:
		bool isProgram() const override { return true; }

		const blockStyle& blocks() const override {
			static const bracedBlocks braces({.quotes = "\"'", .longQuotes = ""});
			return braces;
		}
	};

	class cFormat : public compiledFormat {
	public:
		Strings extensions() const override { return {"c", "cc", "cpp", "cxx"}; }

		const blockStyle& blocks() const override {
			static const bracedBlocks braces({.quotes = "\"'", .longQuotes = "", .hasPreprocessor = true,
				.rawTextAt = rawText::ofCpp, .hasDigitSeparators = true, .hasInitializers = true});
			return braces;
		}

	protected:
		std::string declaration() const override {
			return typesAndMacros() + "|" + TYPED + functionName() + IS_NO_STATEMENT
				// A constructor or destructor, which has no type before it.
				+ R"(|^(?:\w+::)+\x7E?{name}\s*\()" + IS_NO_STATEMENT;
		}

		static std::string typesAndMacros() {
			return R"(^\s*(?:template\s*<.*>\s*)?(?:typedef\s+)?(?:class|struct|union|namespace|enum(?:\s+(?:class|struct))?)\s+)"
				R"((?:\w+::)*{name}(?!\w))" + IS_NO_STATEMENT + R"(|^\s*#\s*define\s+{name}(?!\w)|^\s*using\s+{name}\s*=)"
				R"(|^\s*typedef\b.*\b{name}\s*;)";
		}

		static std::string functionName() { return R"((?:\w+::)*\x7E?{name}\s*\()"; }
	};

	// A header declares what it does not define, so its functions count without a body.
	class cHeaderFormat : public cFormat {
	public:
		Strings extensions() const override { return {"h", "hh", "hpp", "hxx"}; }

	protected:
		std::string declaration() const override { return typesAndMacros() + "|" + TYPED + functionName(); }
	};

	// One with texts between three quotes, which may run over lines.
	class textBlockFormat : public compiledFormat {
	public:
		const blockStyle& blocks() const override {
			static const bracedBlocks braces({.quotes = "\"'", .longQuotes = "", .hasTripleQuotes = true});
			return braces;
		}
	};

	class javaFormat : public textBlockFormat {
	public:
		Strings extensions() const override { return {"java"}; }

	protected:
		std::string declaration() const override {
			return "^\\s*" + ANNOTATIONS + MODIFIERS + R"((?:class|interface|enum|record|@interface)\s+{name}(?!\w)|)"
				+ TYPED + R"({name}\s*\()" + IS_NO_STATEMENT
				// A method with types of its own, or such a constructor, which returns none.
				+ "|^\\s*" + ANNOTATIONS + MODIFIERS + TYPE_PARAMETERS + "\\s*" + ANNOTATIONS
				+ R"((?:\w[\w<>,.?&\[\]]*+\s++(?:\?\s++)?)*{name}\s*\()" + IS_NO_STATEMENT;
		}
	};

	class csharpFormat : public textBlockFormat {
	public:
		Strings extensions() const override { return {"cs", "csx"}; }

		const blockStyle& blocks() const override {
			static const bracedBlocks braces({.quotes = "\"'", .longQuotes = "", .hasTripleQuotes = true,
				.hasPreprocessor = true, .hasRawTriples = true, .hasVerbatimTexts = true});
			return braces;
		}

	protected:
		std::string declaration() const override {
			return "^\\s*" + MODIFIERS + R"((?:class|interface|enum|record(?:\s+(?:struct|class))?|struct|namespace)\s+)"
				R"((?:\w+\.)*{name}(?!\w)|)"
				+ TYPED + R"({name}\s*(?:<[^<>]*>\s*)?\()" + IS_NO_STATEMENT
				// A property.
				+ R"(|^\s*(?:(?:public|protected|private|internal|static|virtual|override|abstract|required)\s+)+)"
				R"([\w<>,\[\]?.]+\s+{name}\s*(?:\{|=>))";
		}
	};

	class goFormat : public compiledFormat {
	public:
		Strings extensions() const override { return {"go"}; }

		const blockStyle& blocks() const override {
			static const bracedBlocks braces({.rawQuotes = "`"});
			return braces;
		}

	protected:
		std::string declaration() const override {
			return R"(^func\s+(?:\([^)]*\)\s*)?{name}(?!\w)|^(?:type|var|const)\s+{name}(?!\w))";
		}
	};

	class rustFormat : public compiledFormat {
	public:
		Strings extensions() const override { return {"rs"}; }

		const blockStyle& blocks() const override {
			static const bracedBlocks braces({.quotes = "\"'", .longQuotes = "\"", .hasLifetimes = true,
				.rawTextAt = rawText::ofRust});
			return braces;
		}

	protected:
		std::string declaration() const override {
			return R"re(^\s*(?:pub(?:\([^)]*\))?\s+)?(?:(?:const|async|unsafe|default|extern(?:\s+"[^"]*")?)\s+)*)re"
				R"re((?:(?:fn|struct|enum|trait|union|mod|type|const|static(?:\s+mut)?)\s+|macro_rules!\s*){name}(?!\w))re"
				R"re(|^\s*(?:unsafe\s+)?impl\b[^{]*\b{name}(?!\w))re";
		}
	};

	class kotlinFormat : public textBlockFormat {
	public:
		Strings extensions() const override { return {"kt", "kts"}; }

		const blockStyle& blocks() const override {
			static const bracedBlocks braces({.quotes = "\"'", .longQuotes = "", .hasTripleQuotes = true,
				.hasRawTriples = true});
			return braces;
		}

	protected:
		// A val inside a function is a local variable: only one at the edge or marked const is a declaration.
		std::string declaration() const override {
			return "^\\s*" + ANNOTATIONS + MODIFIERS + R"((?:(?:enum\s+class|class|interface|object|typealias)\s+{name}(?!\w))"
				R"(|fun\s+(?:)" + TYPE_PARAMETERS + R"(\s*)?(?:[\w.<>?]+\.)?{name}\s*\()"
				R"(|const\s+val\s+{name}(?!\w))|^)" + MODIFIERS + R"(va[lr]\s+{name}(?!\w))";
		}
	};

	class swiftFormat : public compiledFormat {
	public:
		Strings extensions() const override { return {"swift"}; }

		const blockStyle& blocks() const override {
			static const bracedBlocks braces({.quotes = "\"", .longQuotes = "", .hasTripleQuotes = true,
				.hasPreprocessor = true, .rawTextAt = rawText::ofSwift});
			return braces;
		}

	protected:
		std::string declaration() const override {
			return "^\\s*" + ANNOTATIONS + MODIFIERS + R"((?:(?:class|struct|enum|protocol|actor|extension|typealias|func)\s+)"
				R"({name}(?!\w)|(?={name}\b)init\b))";
		}
	};
}

void formatKinds::addCompiled(fileFormats::list& formats) {
	formats.push_back(std::make_unique<cFormat>());
	formats.push_back(std::make_unique<cHeaderFormat>());
	formats.push_back(std::make_unique<javaFormat>());
	formats.push_back(std::make_unique<csharpFormat>());
	formats.push_back(std::make_unique<goFormat>());
	formats.push_back(std::make_unique<rustFormat>());
	formats.push_back(std::make_unique<kotlinFormat>());
	formats.push_back(std::make_unique<swiftFormat>());
}
