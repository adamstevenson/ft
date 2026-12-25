#include "localServer.h"

#include "portHolders.h"
#include "urlParts.h"

namespace {
	const Strings LOCAL_HOSTS = {"127.0.0.1", "localhost", "[::1]"};
}

std::string localServer::words(const std::string& url) {
	const std::optional<urlParts> parts = urlParts::of(url);
	if(!parts || !parts->port || !text::isOneOf(text::lower(parts->host), LOCAL_HOSTS)) return "";
	const portHolders holders = portHolders::onPort(*parts->port, socketTable::TCP);
	if(!holders.isHeld()) return "";
	return " | served here by: " + holders.holding();
}
