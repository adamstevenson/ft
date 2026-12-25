#include "recordMode.h"

recordedCall recordedCall::of(const testCase& test, const Strings& arguments, const programOptions& options) {
	Strings recorded = arguments;
	recorded.insert(recorded.begin(), "--records");
	const programAnswer answer = test.ft(recorded, options);
	const Json record = answer.json();
	recordedCall call;
	call.printed = answer.all();
	if(!record.isObject()) {
		call.output = answer.all();
		return call;
	}
	call.exit = static_cast<int>(record["exit"].integer());
	call.verdict = record["verdict"].text();
	call.output = record["output"].text();
	call.data = record["data"].text();
	call.notes = record["notes"].texts();
	call.files = record["files"].texts();
	return call;
}

recordedCall recordedCall::besideText(const testCase& test, const Strings& arguments, const programOptions& options) {
	const programAnswer text = test.ft(arguments, options);
	recordedCall call = of(test, arguments, options);
	call.isSameText = call.output == text.output;
	return call;
}
