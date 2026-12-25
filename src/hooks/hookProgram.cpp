#include "hookProgram.h"

#include "fail.h"
#include "hookSettings.h"
#include "javaScriptJson.h"
#include "process.h"
#include "toolMentions.h"

int hookProgram::run(const hook& hook) {
	const std::optional<ftError> failure = failureOf([&] {
		const Json payload = javaScriptJson::parse(console::input()).value;
		if(!payload.isObject()) fail("stdin holds no JSON object");
		toolMentions::hide(hookSettings::toolsOff());
		hook.answer(hookCall(payload));
	});
	if(failure) console::err(hook.name() + ": " + failure->message + "\n");
	console::flush();
	return FT_OK;
}

int hookProgram::finish(const std::function<int()>& work) {
	int exitCode = FT_OK;
	const std::optional<ftError> failure = failureOf([&] { exitCode = work(); });
	console::flush();
	if(!failure) return exitCode;
	console::err(text::trimRight(failure->message) + "\n");
	return failure->exitCode;
}

std::string hookProgram::command(const std::string& words) {
	return text::shellQuoted(process::ownPath()) + " " + words;
}
