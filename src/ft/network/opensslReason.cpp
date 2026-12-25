#include "opensslReason.h"

#include <cstring>
#include <openssl/err.h>
#include <openssl/ssl.h>

std::string opensslReason::of(unsigned long problem) {
	const int reason = ERR_GET_REASON(problem);
	if(ERR_SYSTEM_ERROR(problem)) return std::strerror(reason);
	const char* words = ERR_reason_error_string(problem);
	if(words != nullptr) return words;
	const bool isAlert = ERR_GET_LIB(problem) == ERR_LIB_SSL && reason >= SSL_AD_REASON_OFFSET;
	if(isAlert) return "TLS alert " + std::to_string(reason - SSL_AD_REASON_OFFSET);
	return "OpenSSL error " + std::to_string(reason);
}
