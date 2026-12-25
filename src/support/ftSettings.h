#pragma once
#include "json.h"
#include "text.h"

#include <string>

// What the user's settings file says, every key of it checked: a key or a name that means nothing is an error, so a
// typing error never leaves a tool on that the user thinks is off.
class ftSettings {
public:
	// The settings of a document as settingsFile::document() gives it.
	static ftSettings of(const Json& document);
	// Those of the user's file, read once in the life of the process.
	static const ftSettings& current();

	// Tools are named without their ft_, here and below.
	bool isOn(const std::string& tool) const { return !text::isOneOf(tool, off); }
	const Strings& toolsOff() const { return off; }
	// Whether the server offers the tool: it is on, and ft_rs also has a relay that can be run, so that nobody sees
	// a tool that can only fail.
	bool serves(const std::string& tool) const;
	// The programs ft_exec runs beside its own list.
	const Strings& programs() const { return addedPrograms; }
	// The program ft_rs hands its command to, '' for none.
	const std::string& relay() const { return relayProgram; }
	// Where that program is, '' when it is not there or cannot be run. FTMCP_RS_BINARY, which the tests set to their
	// own, comes before it.
	std::string relayPath() const;
	// The zone ft time and ft cron show beside UTC, '' for the machine's.
	const std::string& zone() const { return shownZone; }

private:
	Strings off;
	Strings addedPrograms;
	std::string relayProgram;
	std::string shownZone;
};
