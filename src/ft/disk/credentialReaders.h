#pragma once
#include <string>

// "; a value in it looks like a Slack token (xoxb-), and mode 640 lets owner and group read it, not others" for a
// file that holds a secret-shaped value, so who may read it is on the line that shows it. The value is named by its
// form alone, never put in a class such as "credential": the reader's policy defines its own classes, and only it says
// which forms count. A placeholder of the form is reported the same.
class credentialReaders {
public:
	// kind is secretRules::tokenKind() of the file's text; '' for no such value gives ''.
	static std::string words(const std::string& path, const std::string& kind);
};
