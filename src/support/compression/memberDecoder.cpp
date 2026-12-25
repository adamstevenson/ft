#include "byteCodec.h"

#include <algorithm>

byteCodec::progress memberDecoder::step(std::string_view& input, room& output, bool isLast) {
	if(isBetweenMembers) {
		input.remove_prefix(std::min(input.find_first_not_of('\0'), input.size()));
		if(input.empty() && !isLast) return progress::going;
		if(input.empty() || !startsMember(input.front())) return progress::done;
		startMember();
		isBetweenMembers = false;
	}
	const progress reached = decode(input, output);
	if(reached != progress::done || (input.empty() && isLast)) return reached;
	isBetweenMembers = true;
	return progress::going;
}
