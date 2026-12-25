#include "sourceText.h"

#include "decodedFile.h"
#include "fail.h"
#include "fileProbe.h"

sourceText sourceText::of(const std::string& given) {
	const std::string path = fileProbe::ofDecodedText(given).path();
	if(!decodedFile::holdsText(path)) fail("refusing binary file: " + path);
	return {path, decodedFile::text(path)};
}

std::string sourceText::readingWords() const {
	const std::string howRead = decodedFile::howRead(path);
	if(howRead.empty()) return "";
	return ", " + howRead;
}
