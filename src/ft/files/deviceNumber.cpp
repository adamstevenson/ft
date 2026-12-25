#include "deviceNumber.h"

#include "text.h"

std::string deviceNumber::text(dev_t device) {
	const unsigned long long number = device;
	const unsigned major = static_cast<unsigned>((number >> 8) & 0xfff);
	const unsigned minor = static_cast<unsigned>((number & 0xff) | ((number >> 12) & 0xfff00));
	return ::text::format("%02x:%02x", major, minor);
}
