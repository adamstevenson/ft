#pragma once
#include "programAnswer.h"

#include <string>

// Whether something on this machine takes a connection on a port.
namespace listeningPorts {
	inline bool takesConnections(const std::string& port) {
		return programAnswer::of({"bash", "-c", "exec 3<>/dev/tcp/127.0.0.1/" + port}).exit == 0;
	}
}
