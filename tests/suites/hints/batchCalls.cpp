#include "batchCalls.h"

#include <algorithm>

namespace {
	const std::string MARKER = "@@ft-hint-0123abcd@@";

	std::string marked(const std::string& payload) {
		return text::replace("@@", MARKER, payload);
	}
}

Strings batchCalls::replaceNotes(testCase& test, const std::string& content, const std::string& anchor,
	const std::string& replacement, const std::string& words) {
	test.write("edited.txt", content);
	const programAnswer edited = test.ft({"batch", "edited.txt"},
		{.input = marked("@@ replace\n" + anchor + "\n@@ with\n" + replacement + "\n")});
	if(edited.exit != 0) return {"batch failed: " + edited.all()};
	Strings notes;
	for(const std::string& note : edited.notes()) {
		if(text::contains(note, words)) notes.push_back(note);
	}
	return notes;
}

batchCalls::report batchCalls::ofFolder(testCase& test, const namedFiles& files, const Strings& edited,
	const std::string& payload, const Strings& flags) {
	const std::string folder = test.newFolder();
	for(const auto& [name, content] : files) test.write(folder + "/" + name, content);
	Strings arguments = {"--relative-to", folder, "batch", "--json"};
	arguments.insert(arguments.end(), flags.begin(), flags.end());
	for(const std::string& name : edited) arguments.push_back(folder + "/" + name);
	const programAnswer answer = test.ft(arguments, {.input = marked(payload)});
	const std::string json = answer.output.substr(std::min(answer.output.size(), answer.output.find('{')));
	return {Json::parse(json).value, test.read(folder + "/" + edited[0])};
}

batchCalls::report batchCalls::ofFile(testCase& test, const std::string& content, const std::string& payload,
	const Strings& flags) {
	return ofFolder(test, {{"file.txt", content}}, {"file.txt"}, payload, flags);
}
