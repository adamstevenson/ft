#include "ftProgram.h"

#include "callCancel.h"
#include "exitStatus.h"
#include "fail.h"
#include "files.h"
#include "ftApp.h"
#include "ftReport.h"
#include "ftSchema.h"
#include "givenValue.h"

namespace {
	std::string otherProgram() {
		return process::environmentValue("FTMCP_FT_BINARY");
	}

	// What an ft that was killed printed may be cut anywhere, so none of it is taken for an answer.
	void refuseKilled(const process::result& ran) {
		if(ran.signal == 0) return;
		// One that was stopped with the call did not fail by itself.
		callCancel::stopIfAsked();
		std::string message = "ft was " + exitStatus::killedBy(ran.signal) + ", before it had answered in full";
		const std::string errors = text::trim(ran.errors);
		if(!errors.empty()) message += "\n" + errors;
		fail(message);
	}
}

process::result ftProgram::run(const Strings& arguments, const std::string& input) {
	callCancel::stopIfAsked();
	givenValue::refuseNullBytes(arguments);
	const std::string other = otherProgram();
	process::result result;
	if(other.empty()) {
		result = process::runCopy([&]() { return ftApp::main(arguments); }, input);
	} else {
		Strings command = arguments;
		command.insert(command.begin(), other);
		result = process::run({.command = command, .input = input});
	}
	if(!result.started) fail("cannot start ft: " + files::lastProblem());
	return result;
}

ftProgram::answer ftProgram::recorded(Strings arguments, const std::string& input) {
	const bool isOtherProgram = !otherProgram().empty();
	std::string flag = "--raw-records";
	if(isOtherProgram) flag = "--records";
	arguments.insert(arguments.begin(), flag);
	const process::result ran = run(arguments, input);
	refuseKilled(ran);
	Json record;
	if(isOtherProgram) {
		record = Json::parse(ran.output).value;
	} else {
		record = ftReport::readRawRecord(ran.output);
	}
	if(!record.isObject()) {
		record = Json::object({{"exit", ran.exit}, {"output", ran.output}, {"data", ran.output}});
	}
	return {record, ran.errors};
}

Json ftProgram::tools() {
	if(otherProgram().empty()) return ftSchema::tools();
	return Json::parse(run({"schema"}).output).value;
}
