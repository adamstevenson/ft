#include "transferTally.h"

#include "text.h"
#include "wording.h"

void transferTally::countFile(long long size) {
	files++;
	bytes += size;
}

void transferTally::add(const transferTally& other) {
	files += other.files;
	links += other.links;
	folders += other.folders;
	bytes += other.bytes;
}

std::string transferTally::label() const {
	Strings parts = {quantity::of(files, "file", "files")};
	if(links > 0) parts.push_back(quantity::of(links, "link", "links"));
	if(folders > 0) parts.push_back(quantity::of(folders, "folder", "folders"));
	parts.push_back(byteSize::exact(bytes));
	return text::join(", ", parts);
}
