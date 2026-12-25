#include "bracedBlocks.h"
#include "fileFormats.h"
#include "lineStyles.h"
#include "tagBlocks.h"

// What machines are built and set up from.
namespace {
	class apacheFormat : public fileFormat {
	public:
		Strings extensions() const override { return {"htaccess"}; }

		std::string pathPattern() const override {
			return "~(?:^|/)(?:httpd|apache2?)[^/]*\\.conf$|(?:^|/)(?:apache2|httpd)/(?:.*\\.conf|sites-[^/]+/[^/]+)$~";
		}

		const blockStyle& blocks() const override {
			static const tagBlocks tags;
			return tags;
		}

	protected:
		std::string declaration() const override { return R"re(^\s*<\w+\s+(?:[^>]*[\s"/!])?{name}(?![\w-]))re"; }
		std::string outlined() const override { return R"(^\s*<\w)"; }
	};

	class nginxFormat : public fileFormat {
	public:
		Strings extensions() const override { return {"nginx"}; }

		std::string pathPattern() const override {
			return "~(?:^|/)nginx[^/]*\\.conf$|(?:^|/)nginx/(?:.*\\.conf|sites-[^/]+/[^/]+)$~";
		}

		const blockStyle& blocks() const override {
			static const bracedBlocks braces({.lineComments = {"#"}, .hasBlockComments = false, .quotes = "\"'",
				.longQuotes = "", .carriers = ""});
			return braces;
		}

	protected:
		std::string declaration() const override {
			return R"(^\s*(?:upstream\s+|(?:map|geo|split_clients)\s+\S+\s+|location\s+(?:[=\x7E^*]+\s*)?){name}(?=[\s{]|$))"
				R"(|^\s*{name}\s*\{)";
		}

		std::string outlined() const override {
			return R"(^\s*(?:http|events|stream|server|types)\s*\{|^\s*(?:upstream|map|geo|location|if)\b.*\{)";
		}
	};

	class dockerfileFormat : public fileFormat {
	public:
		Strings extensions() const override { return {"dockerfile"}; }

		std::string pathPattern() const override {
			return "~(?:^|/)(?:Dockerfile|Containerfile)(?:\\.[\\w.-]+)?$~";
		}

		const blockStyle& blocks() const override {
			static const sectionBlocks stages("~^\\s*FROM\\b~i");
			return stages;
		}

	protected:
		std::string declaration() const override {
			return R"((?i)^\s*FROM\s.*\sAS\s+{name}(?![\w-])|^\s*(?:ARG|ENV)\s+{name}(?!\w))";
		}

		std::string outlined() const override { return R"((?i)^\s*(?:FROM|EXPOSE|ENTRYPOINT|CMD)\s)"; }
	};

	class makefileFormat : public fileFormat {
	public:
		Strings extensions() const override { return {"mk", "mak"}; }
		std::string pathPattern() const override { return "~(?:^|/)(?:GNU)?[Mm]akefile$~"; }

		const blockStyle& blocks() const override {
			static const indentedBlocks recipes;
			return recipes;
		}

	protected:
		std::string declaration() const override {
			return R"(^{name}(?:[ \t]+[^\s:=#]+)*[ \t]*(?::(?!=)|[:?+!]?=)|^define\s+{name}(?!\S))";
		}

		std::string outlined() const override { return R"(^(?!\.PHONY\b)[^\s:=#][^:=#]*:(?!=)|^define\s)"; }
	};

	class terraformFormat : public fileFormat {
	public:
		Strings extensions() const override { return {"tf", "tfvars", "hcl"}; }

		const blockStyle& blocks() const override {
			static const bracedBlocks braces({.lineComments = {"#", "//"}, .quotes = "\"", .longQuotes = "",
				.heredoc = R"(~\G<<-?\s*([A-Za-z_]\w*)\s*$~)", .carriers = "="});
			return braces;
		}

	protected:
		std::string declaration() const override {
			return R"re(^\s*\w+\s+(?:"[^"]*"\s+)?"{name}"\s*\{|^\s*{name}\s*(?:=|\{))re";
		}

		std::string outlined() const override { return R"(^\w[^=]*\{)"; }
	};
}

void formatKinds::addServers(fileFormats::list& formats) {
	formats.push_back(std::make_unique<apacheFormat>());
	formats.push_back(std::make_unique<nginxFormat>());
	formats.push_back(std::make_unique<dockerfileFormat>());
	formats.push_back(std::make_unique<makefileFormat>());
	formats.push_back(std::make_unique<terraformFormat>());
}
