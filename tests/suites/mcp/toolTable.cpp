// The tools the server lists: which there are, how many bytes they take of a model's context, and that they are what
// `ft schema` prints.
#include "mcpSuite.h"
#include "regex.h"

#include <algorithm>
#include <map>

namespace {
	// In the order they are served.
	std::vector<Json> servedTools() {
		const Json listed = mcpSuite::converse({{"tools/list"}})[1];
		return listed["result"]["tools"].items();
	}

	std::map<std::string, Json> toolsByName() {
		std::map<std::string, Json> byName;
		for(const Json& tool : servedTools()) byName[tool["name"].text()] = tool;
		return byName;
	}

	Strings servedNames() {
		Strings names;
		for(const Json& tool : servedTools()) names.push_back(tool["name"].text());
		return names;
	}

	bool holds(const Strings& names, const std::string& name) {
		return std::find(names.begin(), names.end(), name) != names.end();
	}

	const Json& propertiesOf(const Json& tool) {
		return tool["inputSchema"]["properties"];
	}

	// A shared parameter is served as its type alone; its meaning is in the server instructions.
	bool hasSharedFilter(const Json& tool) {
		return propertiesOf(tool)["filter"] == Json::object({{"type", "string"}});
	}

	void names(testCase& test) {
		const Strings served = servedNames();
		for(const std::string expected : {"ft_show", "ft_grep", "ft_ls", "ft_stats", "ft_tally", "ft_ps", "ft_outline",
			"ft_replace", "ft_def", "ft_run", "ft_exec", "ft_pipe"}) {
			test.check("tools/list names " + expected, holds(served, expected));
		}
		test.check("tools/list no longer names ft_setlines", !holds(served, "ft_setlines"));

		const Strings expected = {"ft_wait", "ft_kill", "ft_port", "ft_http", "ft_time", "ft_mkdir", "ft_mv", "ft_cp",
			"ft_find", "ft_stat", "ft_du", "ft_df", "ft_hash", "ft_diff", "ft_encoding", "ft_archive", "ft_tmp", "ft_snapshot",
			"ft_chmod", "ft_link", "ft_tail", "ft_json", "ft_table", "ft_decode", "ft_secrets", "ft_test", "ft_git_status",
			"ft_limits", "ft_env", "ft_mem", "ft_service", "ft_cron", "ft_sys", "ft_whoami", "ft_dns", "ft_tls", "ft_reach",
			"ft_each", "ft_retry", "ft_job", "ft_tally", "ft_exec", "ft_ls", "ft_stats", "ft_ps", "ft_pipe", "ft_grep", "ft_run",
			"ft_git", "ft_rs", "ft_rm", "ft_index"};
		const bool holdsAll = std::all_of(expected.begin(), expected.end(), [&](const std::string& name) {
			return holds(served, name);
		});
		test.check("tools/list serves all fifty-eight tools, no setlines or open",
			served.size() == 58 && holdsAll && !holds(served, "ft_open") && !holds(served, "ft_setlines"),
			text::join(",", served));

		const std::string git = toolsByName()["ft_git"]["description"].text();
		test.check("ft_git description names counting as a git step piped into ft_tally, and the reading commands",
			text::contains(git, "uniq -c") && text::contains(git, "ft_tally") && text::contains(git, "shortlog"), git);
	}

	std::size_t bytesOf(const Json& tool) {
		return tool["description"].text().size() + tool["inputSchema"].plain().size();
	}

	void checkBytes(testCase& test, const std::string& label, std::size_t bytes, std::size_t most) {
		test.check(label, bytes > 0 && bytes <= most, std::to_string(bytes) + " bytes");
	}

	// Every description and schema is loaded into the model's context, so their size is a cost on every run. The tools are
	// deferred, so a session pays only for those it loads, but the first set (show and write) and the files set (grep, ls)
	// load in almost every run. Raise a budget on purpose, never by drift.
	void sizes(testCase& test) {
		std::map<std::string, std::size_t> bytes;
		std::size_t all = 0;
		Strings alwaysLoaded;
		std::size_t alwaysLoadedBytes = 0;
		for(const Json& tool : servedTools()) {
			const std::string name = tool["name"].text();
			bytes[name] = bytesOf(tool);
			all += bytes[name];
			if(tool["_meta"]["anthropic/alwaysLoad"] != Json(true)) continue;
			alwaysLoaded.push_back(name);
			alwaysLoadedBytes += bytes[name];
		}
		checkBytes(test, "the tool descriptions and schemas stay within 44000 bytes", all, 44000);
		const std::size_t firstSet = bytes["ft_show"] + bytes["ft_write"];
		checkBytes(test, "the first set, ft_show and ft_write, stays within 2270 bytes", firstSet, 2270);
		checkBytes(test, "ft_show, ft_write, ft_grep and ft_ls together stay within 5020 bytes",
			firstSet + bytes["ft_grep"] + bytes["ft_ls"], 5020);
		// The tools most tasks use carry _meta anthropic/alwaysLoad, so Claude Code keeps them in the cached prompt prefix
		// instead of behind ToolSearch; every turn re-reads them, so their size is held too.
		std::sort(alwaysLoaded.begin(), alwaysLoaded.end());
		test.same("the tools most tasks use are always loaded and the rest deferred", alwaysLoaded,
			Json::list({"ft_batch", "ft_find", "ft_grep", "ft_ls", "ft_pipe", "ft_show", "ft_write"}));
		checkBytes(test, "the always-loaded tools stay within 11010 bytes", alwaysLoadedBytes, 11010);
		checkBytes(test, "ft_pipe, with every step tool's parameters, stays within 3500 bytes", bytes["ft_pipe"], 3500);
	}

	void parameters(testCase& test) {
		// Tools whose paths, files or base mean something of their own keep a description of it.
		const Strings ownMeanings = {"ft_job", "ft_rm", "ft_replace", "ft_mkdir", "ft_archive", "ft_snapshot", "ft_df"};
		std::map<std::string, Json> tools = toolsByName();
		Strings withoutUsual;
		Strings described;
		Strings filtered;
		Strings unfiltered;
		for(const auto& [name, tool] : tools) {
			const Json& properties = propertiesOf(tool);
			const Json& timeout = properties["timeout"]["description"];
			if(!timeout.isNull() && !regex::matches("~\\((default )?\\d+~", timeout.text())) withoutUsual.push_back(name);
			if(hasSharedFilter(tool)) {
				filtered.push_back(name);
			} else {
				unfiltered.push_back(name);
			}
			if(holds(ownMeanings, name)) continue;
			for(const std::string shared : {"base", "filter", "paths", "files"}) {
				if(!properties[shared]["description"].isNull()) described.push_back(name + "." + shared);
			}
		}
		test.check("every timeout says how long it is when none is given, where ft_retry reads it",
			!tools.empty() && withoutUsual.empty(), text::join(",", withoutUsual));
		test.check("the shared parameters carry no description, but where a tool means something else by the name",
			!tools.empty() && described.empty(), text::join(", ", described));
		const auto offersFilter = [&tools](const std::string& name) { return propertiesOf(tools[name]).has("filter"); };
		test.check("an editor offers no filter while a reader does",
			offersFilter("ft_show") && tools.contains("ft_batch") && !offersFilter("ft_batch") && tools.contains("ft_write")
			&& !offersFilter("ft_write"));
		// The output filter is the dispatcher's, on every tool but the nine editors (a status, nothing to sift): no tool has
		// a filter of its own.
		test.check("every tool takes the output filter but the nine editors",
			unfiltered == Strings{"ft_batch", "ft_chmod", "ft_cp", "ft_link", "ft_mkdir", "ft_mv", "ft_replace", "ft_rm",
				"ft_write"}
			&& holds(filtered, "ft_pipe") && holds(filtered, "ft_show"),
			text::join(",", unfiltered));

		test.check("ft_grep schema carries exclude (the parameter this test guards)",
			propertiesOf(tools["ft_grep"]).has("exclude"));
		const Json replacing = propertiesOf(tools["ft_replace"]);
		const Json batchSchema = tools["ft_batch"]["inputSchema"];
		test.check("ft_replace schema carries the regex-only options", replacing.has("window") && replacing.has("regex"));
		test.check("ft_batch schema keeps its map shape",
			!batchSchema["additionalProperties"]["items"]["properties"]["anchor"].isNull());
		test.check("CLI-only flags stay out of the MCP face",
			!batchSchema["properties"].has("json") && !replacing.has("diff"));
	}

	// No drift: every ft-backed tool the server lists is what `ft schema` prints, and every tool ft schema prints is
	// served.
	void asInSchema(testCase& test) {
		const programAnswer schema = test.ft({"schema"});
		const Json printed = schema.json();
		test.check("ft schema prints a JSON list of tools", printed.size() == 50, schema.output);
		std::map<std::string, Json> served = toolsByName();
		for(const Json& tool : printed.items()) {
			const std::string name = tool["name"].text();
			test.check("tools/list serves " + name, served.contains(name));
			if(!served.contains(name)) continue;
			test.same(name + " description is the one ft schema prints", served[name]["description"], tool["description"]);
			Json inputSchema = served[name]["inputSchema"];
			if(hasSharedFilter(served[name])) inputSchema["properties"].fields().erase("filter");
			test.same(name + " inputSchema is the one ft schema prints, with the shared filter",
				inputSchema, tool["inputSchema"]);
		}
	}

	const std::string SIGNATURE_LEAD = "Parameters, * required; every tool also takes base and filter "
		"(no filter: mkdir, mv, cp, chmod, link): ";
	// The tools that are no step, in the order ft_pipe names them.
	const Strings REFUSED = {"batch", "write", "rm", "replace", "rs", "pipe"};

	struct signature {
		std::string tool;
		Strings entries;
	};

	// "show(file*,start) grep(...)" as each tool and its parameters.
	std::vector<signature> signaturesIn(const std::string& listed) {
		std::vector<signature> signatures;
		for(const regex::match& found : regex::all("~(\\w+)\\(([^)]*)\\)~", listed)) {
			Strings entries = text::split(",", found[2]);
			std::erase(entries, "");
			signatures.push_back({found[1], entries});
		}
		return signatures;
	}

	// How the entries of a tool differ from its schema: its parameters in order, base and filter left out unless required,
	// * on the required ones.
	Strings mismatchesOf(const signature& listed, const Json& schema) {
		const Strings required = schema["required"].texts();
		Strings expected;
		for(const auto& [parameter, described] : schema["properties"].fields()) {
			if(holds(required, parameter) || !holds({"base", "filter"}, parameter)) expected.push_back(parameter);
		}
		Strings mismatches;
		Strings named;
		for(const std::string& entry : listed.entries) {
			const std::string name = regex::replace("~[*= ].*$~", "", entry);
			named.push_back(name);
			const bool isMarked = text::contains(entry, "*");
			if(isMarked != holds(required, name)) mismatches.push_back(listed.tool + "." + entry + " required mark");
		}
		if(named != expected) {
			mismatches.push_back(listed.tool + ": " + text::join(",", named) + " for " + text::join(",", expected));
		}
		return mismatches;
	}

	// ft_pipe's description ends with the parameter names of every tool a step can name, made from the served schemas:
	// name(required*,other,action*=one|two), base and filter said once in the lead.
	void pipeSignatures(testCase& test) {
		std::map<std::string, Json> tools = toolsByName();
		const std::string description = tools["ft_pipe"]["description"].text();
		const std::size_t leadAt = description.find(SIGNATURE_LEAD);
		test.check("ft_pipe's description ends with the step tools' parameters, base and filter said once",
			leadAt != std::string::npos, description);
		if(leadAt == std::string::npos) test.stop("no list of parameters to look into");

		Strings stepTools;
		for(const std::string& name : servedNames()) {
			if(!holds(REFUSED, name.substr(3))) stepTools.push_back(name.substr(3));
		}
		Strings listed;
		Strings mismatches;
		for(const signature& signature : signaturesIn(description.substr(leadAt + SIGNATURE_LEAD.size()))) {
			listed.push_back(signature.tool);
			const Strings found = mismatchesOf(signature, tools["ft_" + signature.tool]["inputSchema"]);
			mismatches.insert(mismatches.end(), found.begin(), found.end());
		}
		test.check("the list names every tool a step can name, in the served order, and no other",
			listed == stepTools, text::join(",", listed));
		test.check("the tools a step refuses are not listed",
			std::none_of(REFUSED.begin(), REFUSED.end(), [&listed](const std::string& name) { return holds(listed, name); }));
		test.check("each entry lists its served parameters in order, base and filter left out unless required,"
			" * on the required ones",
			!listed.empty() && mismatches.empty(), text::join("; ", mismatches));
	}

	void pipeDescription(testCase& test) {
		const std::string description = toolsByName()["ft_pipe"]["description"].text();
		const auto says = [&description](const std::string& words) { return text::contains(description, words); };
		test.check("ft_pipe says a step names any tool, loaded or not, and one without pipe runs alone and shows its output",
			says("tool is any ft tool, loaded or not") && says("A step without pipe runs alone and shows its output"),
			description);
		test.check("ft_pipe names every tool that is no step",
			says("Not steps: " + text::join(", ", REFUSED) + "."), description);

		const std::string signatures = description.substr(std::min(description.size(), description.find(SIGNATURE_LEAD)));
		const auto lists = [&signatures](const std::string& words) { return text::contains(signatures, words); };
		test.check("a required shared parameter is still listed: ft_exec needs base",
			lists(" exec(command* [no shell],args,base*,stdin,timeout) "), signatures);
		test.check("the list says that ft_run's code is PHP", lists(" run(file,args,stdin,code [PHP],"), signatures);
		test.check("the action parameters show their values",
			lists(" archive(action*=create|list|read|compare|extract,archive*,")
			&& lists(" tmp(action=new|list|clean,") && lists(" snapshot(action*=save|list|diff|restore|drop,")
			&& lists(" job(action*=start|status|log|stop|clean,") && lists(" du(paths*,limit,newer,by=apparent|disk,"),
			signatures);
	}

	const testGroup GROUP("mcp", {{"names of the tools", names}, {"bytes of the tool table", sizes},
		{"parameters of the tools", parameters}, {"the table against ft schema", asInSchema},
		{"parameters in ft_pipe's description", pipeSignatures}, {"ft_pipe's description", pipeDescription}});
}
