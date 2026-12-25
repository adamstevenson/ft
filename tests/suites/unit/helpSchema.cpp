// ft help and ft schema, and what ft says of a command it does not have.
#include "answerWords.h"
#include "regex.h"
#include "testCase.h"

namespace {
	using namespace answerWords;

	void usage(testCase& test) {
		const programAnswer bare = test.ft({});
		test.check("no args prints usage on stderr", bare.complains("usage"), bare.all());
		test.same("no args exits 1", bare.exit, 1);

		const programAnswer help = test.ft({"help"});
		test.check("help lists commands on stdout", hasAll(help.output, {"replace", "grep"}), help.all());
		test.same("help exits 0", help.exit, 0);
		const programAnswer replaceHelp = test.ft({"help", "replace"});
		test.check("help replace shows replace usage", hasAll(replaceHelp.output, {"replace", "--dry"}), replaceHelp.all());

		const programAnswer unknown = test.ft({"bogus"});
		test.same("unknown command exits 1", unknown.exit, 1);
		test.check("unknown command names the offender", unknown.complains("bogus"), unknown.errors);
	}

	// The ways most programs have of asking for help.
	void helpFlags(testCase& test) {
		const std::string all = test.ft({"help"}).output;
		const std::string ofGrep = test.ft({"help", "grep"}).output;
		for(const std::string flag : {"--help", "-h"}) {
			const programAnswer whole = test.ft({flag});
			test.check("ft " + flag + " is ft help", whole.exit == 0 && whole.output == all, whole.all());
			const programAnswer one = test.ft({"grep", flag});
			test.check("ft grep " + flag + " is ft help grep", one.exit == 0 && one.output == ofGrep, one.all());
		}
		test.write("options.txt", "use --help\n");
		const programAnswer content = test.ft({"grep", "--", "--help", "options.txt"});
		test.check("beside other arguments --help is content", content.exit == 0 && content.says("use --help"),
			content.all());
	}

	void toolTable(testCase& test) {
		const programAnswer answer = test.ft({"schema"});
		const Json schema = answer.json();
		test.check("schema prints valid JSON and exits 0", answer.exit == 0 && schema.isList(), answer.errors);
		Strings names;
		for(const Json& tool : schema.items()) names.push_back(tool["name"].text());
		const Strings expected = {"ft_batch", "ft_write", "ft_rm", "ft_show", "ft_grep", "ft_ls", "ft_stats", "ft_tally",
			"ft_ps", "ft_outline", "ft_index", "ft_def", "ft_replace", "ft_find", "ft_stat", "ft_du", "ft_df", "ft_hash",
			"ft_diff", "ft_encoding", "ft_archive", "ft_tmp", "ft_snapshot", "ft_mkdir", "ft_mv", "ft_cp", "ft_chmod", "ft_link",
			"ft_tail", "ft_json", "ft_table", "ft_decode", "ft_secrets", "ft_test", "ft_git_status", "ft_wait", "ft_kill",
			"ft_limits", "ft_env", "ft_mem", "ft_service", "ft_cron", "ft_sys", "ft_whoami", "ft_time", "ft_port", "ft_http",
			"ft_dns", "ft_tls", "ft_reach"};
		test.check("schema lists the ft-backed tools, batch first", names == expected, text::join(",", names));

		const programAnswer bogus = test.ft({"schema", "bogus"});
		test.check("schema refuses an unknown tool and names the real ones", bogus.exit == 1 && !bogus.complains("ft_grep")
			&& bogus.complains("grep"), bogus.errors);
	}

	void toolAlone(testCase& test) {
		const programAnswer answer = test.ft({"schema", "ft_grep"});
		const Json tool = answer.json();
		const Json& properties = tool["inputSchema"]["properties"];
		test.check("schema <tool> prints that tool alone, with or without the ft_ prefix", tool["name"] == Json("ft_grep")
			&& !properties["clip"]["description"].isNull(), answer.all());
		const Json plainText = Json::object({{"type", "string"}});
		test.check("a shared parameter carries its type and no description in the schema", properties["exclude"] == plainText
			&& properties["files"] == Json::object({{"type", "array"}, {"items", plainText}}) && properties["base"] == plainText,
			properties.plain());

		// The help options and the schema come from one spec: a flag documented in one is in the other.
		const std::string help = regex::replace("~\\s+~", " ", test.ft({"help", "grep"}).output);
		for(const auto& [name, property] : properties.fields()) {
			if(text::isOneOf(name, {"base", "pattern", "files"}) || !property.has("description")) continue;
			const std::string description = property["description"].text();
			test.check("help grep documents what the schema calls " + name,
				text::contains(help, text::part(description, 0, 40)), name);
		}
		test.check("help grep prints the shared parameters' full text",
			text::contains(help, "Skip names matching one of these globs (a,b)"), help);
	}

	void unknownFlag(testCase& test) {
		const programAnswer answer = test.ft({"grep", "--bogus-flag", "x", "nothing.txt"});
		test.check("a flag the spec does not know is not parsed as one", answer.exit == 1, answer.errors);
	}

	const testGroup GROUP("unit", {{"help and usage", usage}, {"help by its flags", helpFlags},
		{"schema of every tool", toolTable},
		{"schema of one tool", toolAlone}, {"a flag no spec knows", unknownFlag}});
}
