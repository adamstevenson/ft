#include "programVersion.h"

// The Makefile defines FT_VERSION.
std::string programVersion::text() {
	return FT_VERSION;
}
