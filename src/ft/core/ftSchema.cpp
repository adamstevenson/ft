#include "ftSchema.h"

#include "ftApp.h"

namespace {
	const Json& definitions() {
		static const Json shared = Json::object({
			{"base", Json::object({{"type", "string"}, {"description", "The absolute folder relative paths resolve against"}})},
			{"filter", Json::object({{"type", "string"},
				{"description", "A PCRE: only the result lines matching it are kept; the first, summary line stays"}})},
			{"paths", Json::object({{"type", "array"},
				{"description", "Files, folders or globs; paths and files are interchangeable"}})},
			{"files", Json::object({{"type", "array"},
				{"description", "Files, folders or globs; paths and files are interchangeable"}})},
			{"name", Json::object({{"type", "string"},
				{"description", "Only files whose name matches one of these globs (a,b or *.{a,b}), as ft_find picks them"}})},
			{"iname", Json::object({{"type", "string"}, {"description", "name in any case"}})},
			{"size", Json::object({{"type", "string"},
				{"description", "Only files of this size, as find takes it: +10M, -1k, 4095c"}})},
			{"type", Json::object({{"type", "string"}, {"description", "Only this type: f (file), d (folder) or l (link)"}})},
			{"exclude", Json::object({{"type", "string"},
				{"description", "Skip names matching one of these globs (a,b), or paths for one with a slash (d/tmp)"}})},
		});
		return shared;
	}

	bool isExposed(const Json& definition) {
		if(definition["hidden"].truthy()) return false;
		return !definition.has("mcp") || definition["mcp"].truthy();
	}

	// A tool none of whose parameters is a path declares 'base' => false, and its schema carries no base.
	bool takesBase(const Json& spec) {
		return !spec.has("base") || spec["base"].truthy();
	}

	bool isListType(const Json& type) {
		if(type.isList()) return text::isOneOf("array", type.texts());
		return type.text() == "array";
	}

	// A 'terse' parameter's name says what it is, and the server instructions define a shared one, so the schema
	// leaves their descriptions to the CLI help.
	Json propertyOf(const Json& definition) {
		Json property = Json::object({{"type", definition["type"]}});
		if(!definition["terse"].truthy() && !definition["shared"].truthy()) {
			property["description"] = definition["description"];
		}
		if(definition.has("enum")) property["enum"] = definition["enum"];
		if(!isListType(definition["type"])) return property;
		property["items"] = Json::object({{"type", "string"}});
		if(definition.has("items")) property["items"] = definition["items"];
		return property;
	}

	// A 'commaList' parameter is a text of names parted by commas, which a call may also give as a list;
	// 'whenTrue' is the value that a bare true stands for; 'needs' names the parameter this one is never given without.
	Json translationOf(const Json& definition) {
		Json translation = Json::object({{"cli", definition["cli"]}, {"type", definition["type"]}});
		for(const char* key : {"flag", "command", "when", "path", "required", "bare", "fields", "fieldsHelp", "joins",
				"commaList", "items", "whenTrue", "needs"}) {
			if(definition.has(key)) translation[key] = definition[key];
		}
		return translation;
	}
}

const Strings sharedParams::FILE_SETS = {"paths", "files"};

Json sharedParams::param(const std::string& name, const Json& cliFacts) {
	Json param = definitions()[name];
	addFields(param, cliFacts);
	param["shared"] = true;
	return param;
}

Json sharedParams::property(const std::string& name) {
	Json property = Json::object({{"type", definitions()[name]["type"]}});
	if(property["type"].text() == "array") property["items"] = Json::object({{"type", "string"}});
	return property;
}

Json sharedParams::alwaysOn(const std::string& note) {
	return Json::object({{"values", Json::list({true, "true", 1, "1"})}, {"note", note}});
}

void sharedParams::addFields(Json& target, const Json& added) {
	for(const auto& [key, value] : added.fields()) target[key] = value;
}

// The order the tools are listed to the model: batch first, because its description sends the model there
// before any read. After the read and edit tools come files and their content, then the system, then the network.
const Strings ftSchema::TOOL_ORDER = {"batch", "write", "rm", "show", "grep", "ls", "stats", "tally", "ps",
	"outline", "index", "def", "replace",
	"find", "stat", "du", "df", "hash", "diff", "encoding", "archive", "tmp", "snapshot", "mkdir", "mv", "cp",
	"chmod", "link", "tail", "json", "table", "decode", "secrets", "test", "git_status",
	"wait", "kill", "limits", "env", "mem", "service", "cron", "sys", "whoami", "time",
	"port", "http", "dns", "tls", "reach"};

Json ftSchema::tools() {
	Json listed = Json::list();
	for(const std::string& name : TOOL_ORDER) {
		const ftCommand* command = ftApp::commandNamed(name);
		if(command != nullptr) listed.push(tool(name, command->spec()));
	}
	return listed;
}

Json ftSchema::tool(const std::string& name, const Json& spec) {
	Json properties = Json::object();
	Json required = Json::list();
	Json translations = Json::object();
	for(const auto& [param, definition] : spec["params"].fields()) {
		if(!isExposed(definition)) continue;
		properties[param] = propertyOf(definition);
		if(definition["required"].truthy()) required.push(param);
		translations[param] = translationOf(definition);
	}
	if(takesBase(spec)) properties["base"] = sharedParams::property("base");
	Json inputSchema = Json::object({{"type", "object"}, {"properties", properties}});
	if(required.size() > 0) inputSchema["required"] = required;
	if(spec.has("mcpSchema")) sharedParams::addFields(inputSchema, spec["mcpSchema"]);
	Json tool = Json::object({
		{"name", "ft_" + name},
		{"command", name},
		{"description", spec["description"]},
		{"inputSchema", inputSchema},
		{"params", translations},
	});
	for(const char* key : {"requiredOneOf", "okExits", "records", "data", "examples", "synonyms", "valueFlags",
			"fileFlags", "coveredParams", "primaryList"}) {
		if(spec.has(key)) tool[key] = spec[key];
	}
	// null is a declaration too: the tool takes no piped input.
	if(spec.has("input")) tool["input"] = spec["input"];
	return tool;
}
