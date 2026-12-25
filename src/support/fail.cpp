#include "fail.h"

#include <exception>

void fail(const std::string& message, int exitCode) {
	throw ftError{message, exitCode};
}

std::optional<ftError> failureOf(const std::function<void()>& work) {
	try {
		work();
	} catch(const ftError& error) {
		return error;
	} catch(const std::exception& error) {
		return ftError{error.what()};
	}
	return std::nullopt;
}
