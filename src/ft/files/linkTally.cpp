#include "linkTally.h"

#include "text.h"
#include "wording.h"

void linkTally::add(const linkChain& chain) {
	links++;
	if(chain.loops()) looping++;
	if(chain.isBroken()) broken++;
	if(chain.isHidden()) hidden++;
}

std::string linkTally::label() const {
	Strings states;
	if(broken > 0) states.push_back(std::to_string(broken) + " broken");
	if(looping > 0) states.push_back(std::to_string(looping) + " looping");
	if(hidden > 0) states.push_back(std::to_string(hidden) + " to where you have no access");
	std::string counted = quantity::readable(links, "symlink", "symlinks");
	if(!states.empty()) counted += " (" + text::join(", ", states) + ")";
	return counted + " not counted as files";
}
