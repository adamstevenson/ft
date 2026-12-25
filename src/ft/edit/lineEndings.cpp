#include "lineEndings.h"

#include "text.h"

#include <algorithm>
#include <vector>

std::string_view lineEndings::at(std::string_view bytes, std::size_t offset, std::string_view otherwise) {
	std::size_t newline = bytes.find('\n', offset);
	if(newline == text::npos) newline = bytes.rfind('\n', offset);
	if(newline == text::npos) return otherwise;
	if(newline > 0 && bytes[newline - 1] == '\r') return "\r\n";
	return "\n";
}

std::string lineEndings::withEnding(const std::string& text, std::string_view ending) {
	if(ending != "\r\n") return text;
	return text::replace("\n", "\r\n", text::replace("\r\n", "\n", text));
}

void lineEndings::add(std::string_view ending) {
	if(!ending.empty()) areCrlf.push_back(ending == "\r\n");
}

std::string lineEndings::restored(std::string_view text) {
	std::string bytes;
	std::size_t copied = 0;
	for(std::size_t newline = text.find('\n'); newline != text::npos; newline = text.find('\n', copied)) {
		bytes += text.substr(copied, newline - copied);
		if(take()) bytes += '\r';
		bytes += '\n';
		copied = newline + 1;
	}
	bytes += text.substr(copied);
	return bytes;
}

std::string lineEndings::inPlaceOf(std::string_view replaced, std::string_view replacement) {
	std::vector<bool> taken;
	for(long long left = text::countOf(replaced, "\n"); left > 0; left--) taken.push_back(take());
	// The last line goes on behind the replaced text, and its ending with it.
	if(!replaced.ends_with('\n')) taken.push_back(next());
	const std::size_t last = taken.size() - 1;
	std::string bytes;
	std::size_t line = 0;
	for(const char character : replacement) {
		if(character == '\n') {
			if(taken[std::min(line, last)] && !bytes.ends_with('\r')) bytes += '\r';
			line++;
		}
		bytes += character;
	}
	return bytes;
}

bool lineEndings::next() const {
	if(areCrlf.empty()) return isLastCrlf;
	return areCrlf.front();
}

bool lineEndings::take() {
	isLastCrlf = next();
	if(!areCrlf.empty()) areCrlf.pop_front();
	return isLastCrlf;
}
