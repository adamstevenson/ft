#include "confinement.h"

#include "claudeKeys.h"
#include "sandbox.h"

#include <string>

int confinement::run(const loopCall& call, const std::function<int()>& work) {
	claudeKeys::forget();
	if(!call.isSandboxed) return work();
	return sandbox::supervise([&](const std::string& temporaryFolder) {
		sandbox::confine({.folder = call.folder, .readable = call.readable, .writable = call.writable,
			.hasNetwork = call.hasNetwork}, temporaryFolder);
		return work();
	});
}
