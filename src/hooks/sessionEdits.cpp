#include "sessionEdits.h"

#include "claudeFolder.h"
#include "fail.h"
#include "files.h"

#include <unordered_set>

namespace {
	constexpr std::size_t MOST_TEXT = 8000;

	// What an edit took out, which is asked for many lines.
	class removedLines {
	public:
		explicit removedLines(const std::string& removed) : text(text::replace("\r\n", "\n", removed)) {
			for(const std::string& line : text::split("\n", text)) lines.insert(line);
			text = "\n" + text + "\n";
		}

		// Whether it holds the line, or several with their line breaks, whole.
		bool hold(const std::string& given) const {
			if(!text::contains(given, "\n")) return lines.contains(given);
			return text::contains(text, "\n" + given + "\n");
		}

	private:
		std::string text;
		std::unordered_set<std::string> lines;
	};

	std::vector<houseStyle::finding> hardOnes(const Json& stored) {
		std::vector<houseStyle::finding> hard;
		for(const Json& each : stored.items()) {
			const houseStyle::finding finding = houseStyle::finding::from(each);
			if(finding.isMustFix) hard.push_back(finding);
		}
		return hard;
	}

	void addTo(Json& state, const sessionEdits::judgedEdit& judged) {
		const auto& [path, edit, found] = judged;
		state["touched"][path] = state["touched"][path].integer() + edit.lines;

		Json standing = Json::list();
		const removedLines removed(edit.removed);
		const Json earlier = state["violations"][path];
		for(const Json& each : earlier.items()) {
			if(!removed.hold(each["text"].text())) standing.push(each);
		}
		for(const houseStyle::finding& each : found) standing.push(each.stored());
		state["violations"][path] = standing;

		std::string all = text::trimLeft(state["written"][path].text() + "\n" + edit.written, "\n");
		if(all.size() > MOST_TEXT) all = all.substr(all.size() - MOST_TEXT);
		state["written"][path] = all;
	}
}

sessionEdits::sessionEdits(const std::string& session)
	: memory(claudeFolder::ofUser().path + "/clean-code-state/" + session + ".json"), state(memory.load()) {}

bool sessionEdits::add(const std::vector<judgedEdit>& edits) {
	return memory.change([&](Json& kept) {
		for(const judgedEdit& each : edits) addTo(kept, each);
		state = kept;
	});
}

orderedMap<std::string, long long> sessionEdits::touched() const {
	orderedMap<std::string, long long> lines;
	for(const auto& [path, count] : state["touched"].fields()) lines[path] = count.integer();
	return lines;
}

std::string sessionEdits::writtenInto(const std::string& path) const {
	return state["written"][path].text();
}

Strings sessionEdits::mustFix(const Strings& paths) const {
	Strings words;
	for(const std::string& path : paths) {
		const std::vector<houseStyle::finding> found = hardOnes(state["violations"][path]);
		if(found.empty() || !files::isFile(path)) continue;
		Strings lines;
		std::unordered_set<std::string> known;
		for(const houseStyle::finding& each : found) {
			lines.push_back(each.text);
			known.insert(each.key());
		}
		const std::vector<houseStyle::finding> standing = houseStyle::in(path, text::join("\n", lines));
		for(const houseStyle::finding& each : standing) {
			if(known.contains(each.key())) words.push_back(each.words(path));
		}
	}
	return words;
}

long long sessionEdits::countHold() {
	const bool isCounted = memory.change([&](Json& kept) {
		kept["blocks"] = kept["blocks"].integer() + 1;
		state = kept;
	});
	if(!isCounted) fail("the turn is let go, as its holds cannot be counted: " + files::lastProblem());
	return std::as_const(state)["blocks"].integer();
}

void sessionEdits::clear() {
	memory.forget();
}
