#include "xxHash32.h"

#include <algorithm>
#include <bit>

namespace {
	constexpr std::uint32_t PRIME_1 = 2654435761U;
	constexpr std::uint32_t PRIME_2 = 2246822519U;
	constexpr std::uint32_t PRIME_3 = 3266489917U;
	constexpr std::uint32_t PRIME_4 = 668265263U;
	constexpr std::uint32_t PRIME_5 = 374761393U;
	constexpr std::size_t STRIPE = 16;
	constexpr std::size_t LANE = 4;

	std::uint32_t laneAt(const char* bytes) {
		std::uint32_t lane = 0;
		for(std::size_t byte = LANE; byte > 0; byte--) lane = lane << 8 | static_cast<std::uint8_t>(bytes[byte - 1]);
		return lane;
	}
}

void xxHash32::addStripe(const char* stripe) {
	for(std::uint32_t& lane : lanes) {
		lane = std::rotl(lane + laneAt(stripe) * PRIME_2, 13) * PRIME_1;
		stripe += LANE;
	}
}

void xxHash32::add(std::string_view bytes) {
	length += bytes.size();
	if(!pending.empty()) {
		const std::size_t missing = std::min(STRIPE - pending.size(), bytes.size());
		pending += bytes.substr(0, missing);
		bytes.remove_prefix(missing);
		if(pending.size() < STRIPE) return;
		addStripe(pending.data());
		pending.clear();
	}
	while(bytes.size() >= STRIPE) {
		addStripe(bytes.data());
		bytes.remove_prefix(STRIPE);
	}
	pending = bytes;
}

std::uint32_t xxHash32::sum() const {
	std::uint32_t sum = PRIME_5;
	if(length >= STRIPE) {
		sum = std::rotl(lanes[0], 1) + std::rotl(lanes[1], 7) + std::rotl(lanes[2], 12) + std::rotl(lanes[3], 18);
	}
	sum += static_cast<std::uint32_t>(length);
	std::string_view left = pending;
	while(left.size() >= LANE) {
		sum = std::rotl(sum + laneAt(left.data()) * PRIME_3, 17) * PRIME_4;
		left.remove_prefix(LANE);
	}
	for(const char byte : left) sum = std::rotl(sum + static_cast<std::uint8_t>(byte) * PRIME_5, 11) * PRIME_1;
	sum = (sum ^ sum >> 15) * PRIME_2;
	sum = (sum ^ sum >> 13) * PRIME_3;
	return sum ^ sum >> 16;
}

std::uint32_t xxHash32::of(std::string_view bytes) {
	xxHash32 hash;
	hash.add(bytes);
	return hash.sum();
}
