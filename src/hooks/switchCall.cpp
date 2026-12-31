#include "switchCall.h"

#include "fail.h"
#include "process.h"

#include <algorithm>
#include <optional>

namespace {
	// The value of the option at the index: what stands after its =, as in --model=opus, or the argument after it, to
	// which the index then moves. Nothing when there is none.
	std::optional<std::string> valueOf(const Strings& arguments, std::size_t& index) {
		const std::string& word = arguments[index];
		const std::size_t sign = word.find('=');
		if(sign != std::string::npos) return word.substr(sign + 1);
		if(index + 1 == arguments.size() || text::startsWith(arguments[index + 1], "--")) return std::nullopt;
		return arguments[++index];
	}
}

switchCall switchCall::of(const std::string& program, const Strings& arguments, const ownOptions& own) {
	switchCall call{.action = arguments[0], .names = {}, .project = "", .isDry = false, .called = {}, .options = {}};
	const std::size_t count = arguments.size();
	for(std::size_t index = 1; index < count; index++) {
		const std::string& word = arguments[index];
		if(!text::startsWith(word, "-")) {
			call.names.push_back(word);
		} else if(word == "--dry-run") {
			call.isDry = true;
		} else if(text::isOneOf(word, own.bare)) {
			call.options[word] = "";
		} else {
			const std::string name = word.substr(0, word.find('='));
			if(name != "--project" && !text::isOneOf(name, own.valued)) {
				fail(program + ": there is no option " + name + "; " + program + " --help lists them", FT_NO_MATCH);
			}
			const std::optional<std::string> value = valueOf(arguments, index);
			if(!value) fail(program + ": " + name + " needs a value", FT_NO_MATCH);
			if(name == CALLING) {
				call.called.push_back(*value);
			} else {
				call.options[name] = *value;
			}
		}
	}
	call.project = call.options.get("--project");
	if(call.options.has("--project") && call.project.empty()) {
		fail(program + ": --project needs a folder", FT_NO_MATCH);
	}
	call.options.erase("--project");
	return call;
}

Strings switchCall::pathsCalled(const std::string& program) const {
	if(called.empty()) return {};
	const Strings off = {"off", "uninstall"};
	if(!text::isOneOf(action, off)) fail(program + ": " + CALLING + " belongs to \"" + program + " off\"", FT_NO_MATCH);
	if(text::isOneOf("", called)) fail(program + ": " + CALLING + " needs a value", FT_NO_MATCH);
	return called;
}

void switchCall::requireNames(const std::string& program, const std::string& what, const Strings& known) const {
	const auto unknown = std::ranges::find_if(names, [&](const std::string& name) { return !text::isOneOf(name, known); });
	if(unknown == names.end()) return;
	fail(program + ": there is no " + what + " \"" + *unknown + "\"; there are: " + text::join(", ", known), FT_NO_MATCH);
}

void switchReport::say(const std::string& line) {
	console::out(line + "\n");
}

std::string switchReport::title(const std::string& program, const std::string& scope, bool isDry) {
	const std::string words = program + " (" + scope + ")";
	if(isDry) return words + ", nothing written";
	return words;
}

std::string switchReport::mark(bool isOn) {
	if(isOn) return "[x] ";
	return "[ ] ";
}

void switchReport::saySaved(const std::string& settings, const std::string& backup) {
	say("  settings: " + settings + ". Sessions that start from now on have the change.");
	if(!backup.empty()) say("  the settings as they were: " + backup);
}
