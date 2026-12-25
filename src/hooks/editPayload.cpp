#include "editPayload.h"

#include "codeFile.h"
#include "pastedJson.h"

#include <algorithm>
#include <ranges>

namespace {
	using namedValues = std::vector<std::pair<std::string, Json>>;

	// Arguments that describe the call. A flag ft adds later is no list of ops, so it needs no place here.
	const Strings SWITCHES = {"base", "dry", "allow_invalid", "expand"};

	long long linesIn(const std::string& path, const std::string& written) {
		const codeFile::lineCounts counts = codeFile(path).countsOf(written);
		return counts.comment + counts.code;
	}

	// Where a call may also give its operations in one list, each with its own file.
	const std::string FLAT_LIST = "edits";

	// One operation where a list of them is meant is that list.
	Json decodedOps(const Json& given) {
		const Json ops = pastedJson::orDecoded(given);
		if(ops["op"].isText()) return Json::list({ops});
		return ops;
	}

	// Last first, so that they are taken off the end in the map's order.
	void addFields(namedValues& pending, const Json& map) {
		for(const auto& field : map.fields() | std::views::reverse) pending.push_back(field);
	}
}

editPayload::editPayload(const hookCall& call) {
	const std::string file(call.input()["file"].textView());
	if(file.empty()) {
		addMap(call, call.input());
		for(const std::string& refused : call.refusedFiles()) edits.erase(refused);
		return;
	}
	const std::string path = call.placed(file);
	fileEdit& edit = edits[path];
	edit.written = call.input()["content"].textView();
	edit.lines = linesIn(path, edit.written);
}

bool editPayload::touchesCode() const {
	return std::ranges::any_of(edits, [](const auto& edit) { return codeFile(edit.first).isCode(); });
}

void editPayload::addMap(const hookCall& call, const Json& map) {
	namedValues pending;
	addFields(pending, map);
	while(!pending.empty()) {
		const auto [name, value] = std::move(pending.back());
		pending.pop_back();
		if(text::isOneOf(name, SWITCHES)) continue;
		const Json together = pastedJson::filesRunTogether(name, value);
		if(!together.isNull()) {
			addFields(pending, together);
			continue;
		}
		const Json given = decodedOps(value);
		if(given.isObject()) {
			addFields(pending, given);
		} else if(name == FLAT_LIST) {
			addFlatList(call, given);
		} else if(given.isList() && given.size() > 0) {
			addOps(call.placed(name), given);
		}
	}
}

void editPayload::addFlatList(const hookCall& call, const Json& ops) {
	for(const Json& given : ops.items()) {
		const Json op = pastedJson::orDecoded(given);
		if(op["file"].isText()) addOps(call.placed(op["file"].text()), Json::list({op}));
	}
}

void editPayload::addOps(const std::string& path, const Json& ops) {
	Strings written;
	std::string removed;
	long long deletes = 0;
	for(const Json& op : ops.items()) {
		if(!op.isObject()) continue;
		if(op["with"].isText()) written.push_back(op["with"].text());
		if(op["with"].isNull()) deletes++;
		if(op["anchor"].isText()) removed += op["anchor"].text() + "\n";
	}
	const std::string text = text::join("\n", written);
	fileEdit& edit = edits[path];
	if(!edit.written.empty()) edit.written += "\n";
	edit.written += text;
	edit.removed += removed;
	edit.lines += linesIn(path, text) + deletes;
}
