#include "hookSettings.h"

#include "fail.h"
#include "files.h"
#include "ftSettings.h"
#include "process.h"
#include "reviewPass.h"
#include "settingsFile.h"

namespace {
	std::string folder() {
		const std::string moved = process::environmentValue("XDG_CONFIG_HOME");
		if(!moved.empty()) return moved + "/ft";
		return settingsFile::expanded("~/.config/ft");
	}

	ftSettings readSettings() {
		ftSettings settings;
		const std::optional<ftError> failure = failureOf([&] { settings = ftSettings::current(); });
		if(failure) console::err("the settings of ft are left out of account: " + failure->message + "\n");
		return settings;
	}

	const ftSettings& settings() {
		static const ftSettings read = readSettings();
		return read;
	}
}

std::string hookSettings::reviewPass() {
	const std::string path = folder() + "/review-pass.md";
	if(!files::exists(path)) return REVIEW_PASS;
	const std::optional<std::string> own = files::read(path);
	if(!own) {
		console::err("the built-in Review Pass is used, as " + path + " cannot be read: " + files::lastProblem() + "\n");
	}
	const std::string pass = text::trim(own.value_or(""));
	if(pass.empty()) return REVIEW_PASS;
	return pass + "\n";
}

std::string hookSettings::relay() {
	return settings().relay();
}

Strings hookSettings::toolsOff() {
	return settings().toolsOff();
}
