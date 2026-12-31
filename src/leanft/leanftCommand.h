#pragma once
#include "leanInstallation.h"
#include "leanPiece.h"
#include "switchCall.h"
#include "text.h"

#include <memory>
#include <string>
#include <vector>

// Turns the pieces of leanft on and off in Claude Code's settings, or says which are on.
class leanftCommand {
public:
	static std::string usage();
	// arguments are those after the program's name; the exit code.
	static int run(const Strings& arguments);

private:
	switchCall call;
	// The ft-mcp there is; '' for none.
	std::string server;
	std::vector<std::unique_ptr<leanPiece>> pieces;
	leanInstallation installation;

	explicit leanftCommand(const switchCall& call);
	int turnOn();
	int turnOff();
	int status() const;

	// What became of the pieces that a call was to turn off: the names of those that are off, and why others stay.
	struct offOutcome {
		Strings turned;
		Strings kept;
		bool isEachOff = true;
	};
	offOutcome turnPiecesOff(bool isHooksOnly);
	// What another installation of leanft wrote, when the call is for what one alone wrote.
	std::string otherWriter() const;
	Strings othersKept(const std::string& writer);

	Strings piecesOn() const;
	// Takes the options of the call over into the choices.
	void choose();
	void chooseTools(const std::string& given);
	// Whether the call is for the piece; one without names is for all of them, and to turn on for those of the session.
	bool isNamed(const leanPiece& piece) const;
	bool isToBeOn(const leanPiece& piece, const Strings& onBefore) const;
	bool isFollowing(const leanPiece& piece) const;
	// Whether each piece that would run the check chosen now is on only in a command of the owner's, which stays as it is.
	bool isCheckRefused(const Strings& asked) const;
	std::string sharedNote(const leanPiece& piece) const;

	std::string title() const;
	void sayPiece(const leanPiece& piece) const;
	void sayTurnedOn(const Strings& asked) const;
	void sayNotes() const;
	void save() const;
};
