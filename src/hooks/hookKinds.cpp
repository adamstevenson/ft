#include "hook.h"

std::vector<std::unique_ptr<hook>> hookKinds::all() {
	std::vector<std::unique_ptr<hook>> hooks;
	for(const auto& make : {ftGuard, searchGuard, reviewGate, ftNudge, cleanCodeLint, cleanCodeNudge, cleanCodeGate}) {
		hooks.push_back(make());
	}
	return hooks;
}
