#pragma once
#include "mcpClient.h"
#include "testCase.h"

#include <string>
#include <vector>

// The settings file of a test, and what a server that reads it tells its client.
namespace settingsSuite {
	// Where the programs a test starts look for the file.
	std::string file();
	void use(testCase& test, const Json& settings);
	// {"tools": {"off": names}} and {"tools": {"only": names}}, each with a relay, so that nothing else is off.
	Json off(const Strings& names);
	Json only(const Strings& names);
	// A program every machine has; it prints the command it is given.
	extern const std::string RELAY;

	// Every tool, as ft_show, less those named without their ft_; sorted.
	Strings allBut(const Strings& tools);

	// What a server puts in front of the model.
	struct offer {
		std::string instructions;
		std::vector<Json> tools;

		static offer of(mcpClient& server);
		// Sorted.
		Strings names() const;
		// The tool's description, '' when it is not served.
		std::string descriptionOf(const std::string& name) const;
		// Where the tool is spoken of: "the instructions", or the names of the tools whose description or schema does.
		Strings placesNaming(const std::string& tool) const;
	};

	// Whether the text names the tool, as ft_kill, ft kill or tool:"kill".
	bool isNamedIn(const std::string& text, const std::string& tool);
}
