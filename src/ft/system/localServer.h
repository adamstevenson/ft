#pragma once
#include <string>

// The process on this machine that serves a url, for a url on 127.0.0.1, ::1 or localhost: a question about a
// local service is often about the process behind it, which a target's name can only suggest.
class localServer {
public:
	// " | served here by: listening on 127.0.0.1 (tcp), pid 1234 php legacy.php --role gateway", '' elsewhere.
	static std::string words(const std::string& url);
};
