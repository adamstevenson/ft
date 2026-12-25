#include "commands.h"
#include "ftApp.h"

namespace {
	struct listed {
		const char* name;
		commands::Made (*make)();
		commands::Made made;
	};

	// In the order ft help shows them. Only a command that is asked for is made.
	std::vector<listed>& table() {
		static std::vector<listed> commandTable = []() {
			std::vector<listed> filled;
			const auto add = [&](const char* name, commands::Made (*make)()) { filled.push_back({name, make, nullptr}); };
			add("replace", commands::replace);
			add("rereplace", commands::rereplace);
			add("setlines", commands::setlines);
			add("grep", commands::grep);
			add("ls", commands::ls);
			add("stats", commands::stats);
			add("tally", commands::tally);
			add("ps", commands::ps);
			add("batch", commands::batch);
			add("show", commands::show);
			add("outline", commands::outline);
			add("index", commands::index);
			add("def", commands::def);
			add("write", commands::write);
			add("rm", commands::rm);
			add("schema", commands::schema);
			add("tools", commands::tools);
			add("find", commands::find);
			add("stat", commands::stat);
			add("du", commands::du);
			add("df", commands::df);
			add("hash", commands::hash);
			add("diff", commands::diff);
			add("encoding", commands::encoding);
			add("archive", commands::archive);
			add("tmp", commands::tmp);
			add("snapshot", commands::snapshot);
			add("mkdir", commands::mkdir);
			add("mv", commands::mv);
			add("cp", commands::cp);
			add("chmod", commands::chmod);
			add("link", commands::link);
			add("tail", commands::tail);
			add("json", commands::json);
			add("table", commands::table);
			add("decode", commands::decode);
			add("secrets", commands::secrets);
			add("test", commands::test);
			add("git_status", commands::gitStatus);
			add("wait", commands::wait);
			add("kill", commands::kill);
			add("limits", commands::limits);
			add("env", commands::env);
			add("mem", commands::mem);
			add("service", commands::service);
			add("cron", commands::cron);
			add("sys", commands::sys);
			add("whoami", commands::whoami);
			add("time", commands::time);
			add("port", commands::port);
			add("http", commands::http);
			add("dns", commands::dns);
			add("tls", commands::tls);
			add("reach", commands::reach);
			return filled;
		}();
		return commandTable;
	}
}

Strings ftApp::commandNames() {
	Strings names;
	for(const listed& command : table()) names.push_back(command.name);
	return names;
}

ftCommand* ftApp::commandNamed(const std::string& name) {
	for(listed& command : table()) {
		if(command.name != name) continue;
		if(!command.made) command.made = command.make();
		return command.made.get();
	}
	return nullptr;
}
