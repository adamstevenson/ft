#include "searchChecks.h"

#include "encoding.h"

#include <openssl/evp.h>

void searchChecks::answersWithin(testCase& test, const std::string& label, double seconds, const Strings& arguments,
	std::string_view words) {
	const programAnswer answer = test.ft(arguments);
	test.check(label, text::contains(answer.all(), words) && answer.processorSeconds < seconds,
		text::format("%.2f seconds: ", answer.processorSeconds) + answer.all());
}

Strings searchChecks::joined(const std::vector<Strings>& parts) {
	Strings all;
	for(const Strings& part : parts) all.insert(all.end(), part.begin(), part.end());
	return all;
}

std::string searchChecks::errorLog() {
	std::string log;
	for(int number = 1; number <= 60; number++) {
		log += "line " + std::to_string(number) + "\n";
		if(number % 3 == 0) log += "ERROR " + std::to_string(number) + "\n";
	}
	return log;
}

std::string searchChecks::inUtf16(std::string_view text) {
	return "\xFF\xFE" + encoding::converted(text, "UTF-16LE", "UTF-8").value_or("");
}

std::string searchChecks::inBigEndianUtf16(std::string_view text) {
	return "\xFE\xFF" + encoding::converted(text, "UTF-16BE", "UTF-8").value_or("");
}

std::string searchChecks::inBase64(std::string_view bytes) {
	std::string encoded((bytes.size() + 2) / 3 * 4 + 1, '\0');
	const int length = EVP_EncodeBlock(reinterpret_cast<unsigned char*>(encoded.data()),
		reinterpret_cast<const unsigned char*>(bytes.data()), static_cast<int>(bytes.size()));
	encoded.resize(static_cast<std::size_t>(length));
	return encoded;
}

std::string searchChecks::inBase64Url(std::string_view bytes) {
	return text::replace("/", "_", text::replace("+", "-", inBase64(bytes)));
}
