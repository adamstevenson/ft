#include "emptyRule.h"

#include "argParser.h"
#include "fail.h"
#include "nameGlobList.h"

void emptyRule::refuse(const flagValues& flags) {
	if(flags.has("--name") && nameGlobList::exact(flags.text("--name")).isEmpty()) {
		fail("name holds no glob; nothing was selected");
	}
	if(flags.has("--regex") && flags.text("--regex").empty()) fail("regex is empty; nothing was selected");
}
