#include "testArchives.h"

#include "text.h"

#include <numeric>
#include <zip.h>
#include <zlib.h>

namespace {
	constexpr std::size_t TAR_BLOCK = 512;
	constexpr int GZIP_WINDOW = 15 + 16;

	bool addMember(zip_t* archive, const testArchives::zipMember& member) {
		zip_int64_t index = -1;
		if(text::endsWith(member.name, "/")) {
			index = zip_dir_add(archive, member.name.c_str(), ZIP_FL_ENC_UTF_8);
		} else {
			// The content has to last until the archive is closed, as the caller's does.
			zip_source_t* source = zip_source_buffer(archive, member.content.data(), member.content.size(), 0);
			index = zip_file_add(archive, member.name.c_str(), source, ZIP_FL_ENC_UTF_8);
		}
		if(index < 0) return false;
		const auto place = static_cast<zip_uint64_t>(index);
		zip_uint8_t system = ZIP_OPSYS_UNIX;
		if(member.mode == 0) system = ZIP_OPSYS_DOS;
		zip_file_set_external_attributes(archive, place, 0, system, static_cast<zip_uint32_t>(member.mode) << 16);
		if(member.isStored) zip_set_file_compression(archive, place, ZIP_CM_STORE, 0);
		return true;
	}

	void put(std::string& header, std::size_t at, const std::string& value) {
		header.replace(at, value.size(), value);
	}
}

bool testArchives::writeZip(const std::string& path, const std::vector<zipMember>& members) {
	zip_t* archive = zip_open(path.c_str(), ZIP_CREATE | ZIP_TRUNCATE, nullptr);
	if(archive == nullptr) return false;
	for(const zipMember& member : members) {
		if(addMember(archive, member)) continue;
		zip_discard(archive);
		return false;
	}
	if(zip_close(archive) == 0) return true;
	zip_discard(archive);
	return false;
}

std::string testArchives::gzip(std::string_view content, int level) {
	z_stream stream = {};
	deflateInit2(&stream, level, Z_DEFLATED, GZIP_WINDOW, MAX_MEM_LEVEL, Z_DEFAULT_STRATEGY);
	std::string packed(deflateBound(&stream, content.size()), '\0');
	stream.next_in = reinterpret_cast<Bytef*>(const_cast<char*>(content.data()));
	stream.avail_in = static_cast<uInt>(content.size());
	stream.next_out = reinterpret_cast<Bytef*>(packed.data());
	stream.avail_out = static_cast<uInt>(packed.size());
	deflate(&stream, Z_FINISH);
	packed.resize(stream.total_out);
	deflateEnd(&stream);
	return packed;
}

std::string testArchives::tarBlocks(const tarMember& member) {
	std::string header(TAR_BLOCK, '\0');
	put(header, 0, member.name.substr(0, 100));
	put(header, 100, text::format("%07o", static_cast<unsigned>(member.mode)));
	put(header, 108, "0000000");
	put(header, 116, "0000000");
	put(header, 124, text::format("%011zo", member.content.size()));
	put(header, 136, text::format("%011llo", static_cast<unsigned long long>(member.modified)));
	put(header, 148, "        ");
	header[156] = member.kind;
	put(header, 157, member.linkTarget.substr(0, 100));
	put(header, 257, "ustar");
	put(header, 263, "00");
	const unsigned sum = std::accumulate(header.begin(), header.end(), 0U,
		[](unsigned total, char byte) { return total + static_cast<unsigned char>(byte); });
	put(header, 148, text::format("%06o", sum) + std::string("\0 ", 2));
	std::string content = member.content;
	content.resize((content.size() + TAR_BLOCK - 1) / TAR_BLOCK * TAR_BLOCK, '\0');
	return header + content;
}

std::string testArchives::tarEnd() {
	return std::string(2 * TAR_BLOCK, '\0');
}
