#include "byteCodec.h"

#include <algorithm>
#include <bzlib.h>
#include <climits>

namespace {
	constexpr char FIRST_BYTE = 'B';
	// In units of 100,000 bytes: the default of the bzip2 program.
	constexpr int BLOCK_SIZE = 9;

	// One call of the library, with what it took and gave accounted for.
	template <typename call>
	int advance(bz_stream& stream, std::string_view& input, byteCodec::room& output, call work) {
		stream.next_in = const_cast<char*>(input.data());
		stream.avail_in = static_cast<unsigned>(std::min<std::size_t>(input.size(), UINT_MAX));
		stream.next_out = output.at;
		stream.avail_out = static_cast<unsigned>(std::min<std::size_t>(output.left, UINT_MAX));
		const unsigned given = stream.avail_in;
		const unsigned offered = stream.avail_out;
		const int code = work();
		input.remove_prefix(given - stream.avail_in);
		output.take(offered - stream.avail_out);
		return code;
	}

	class bzip2Reader : public memberDecoder {
	public:
		bzip2Reader() : memberDecoder(FIRST_BYTE) { BZ2_bzDecompressInit(&stream, 0, 0); }
		bzip2Reader(const bzip2Reader&) = delete;
		bzip2Reader& operator=(const bzip2Reader&) = delete;
		~bzip2Reader() override { BZ2_bzDecompressEnd(&stream); }

	protected:
		progress decode(std::string_view& input, room& output) override {
			const int code = advance(stream, input, output, [this]() { return BZ2_bzDecompress(&stream); });
			if(code == BZ_STREAM_END) return progress::done;
			if(code == BZ_OK) return progress::going;
			return failedFor("the content is damaged");
		}

		void startMember() override {
			BZ2_bzDecompressEnd(&stream);
			stream = {};
			BZ2_bzDecompressInit(&stream, 0, 0);
		}

	private:
		bz_stream stream = {};
	};

	class bzip2Writer : public byteCodec {
	public:
		bzip2Writer() { BZ2_bzCompressInit(&stream, BLOCK_SIZE, 0, 0); }
		bzip2Writer(const bzip2Writer&) = delete;
		bzip2Writer& operator=(const bzip2Writer&) = delete;
		~bzip2Writer() override { BZ2_bzCompressEnd(&stream); }

		progress step(std::string_view& input, room& output, bool isLast) override {
			int action = BZ_RUN;
			if(isLast) action = BZ_FINISH;
			const int code = advance(stream, input, output, [this, action]() { return BZ2_bzCompress(&stream, action); });
			if(code == BZ_STREAM_END) return progress::done;
			if(code == BZ_RUN_OK || code == BZ_FINISH_OK) return progress::going;
			return failedFor("bzip2 failed with code " + std::to_string(code));
		}

	private:
		bz_stream stream = {};
	};
}

byteCodecs::made byteCodecs::bzip2Decoder() {
	return std::make_unique<bzip2Reader>();
}

byteCodecs::made byteCodecs::bzip2Encoder() {
	return std::make_unique<bzip2Writer>();
}
