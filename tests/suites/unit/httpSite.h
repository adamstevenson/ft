#pragma once
#include "fakeServers.h"

#include <string>

// The web the http tests ask: JSON, a large HTML page, redirects, pages of items, a 404, a binary body, a slow answer,
// and echoes of what was sent.
namespace httpSite {
	// Its /tofile redirects to this local file.
	fakeServer start(const std::string& secretFile);
}
