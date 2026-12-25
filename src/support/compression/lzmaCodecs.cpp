#include "byteCodec.h"

#include <lzma.h>

namespace {
	// What the largest setting of xz needs is 65 MB.
	constexpr std::uint64_t MOST_MEMORY = 1ULL << 30;

	std::string reasonFor(lzma_ret code) {
		if(code == LZMA_MEMLIMIT_ERROR) return "it needs over 1 GB of memory";
		if(code == LZMA_FORMAT_ERROR) return "the first bytes are not those of the format";
		if(code == LZMA_OPTIONS_ERROR) return "it uses options that are not supported";
		if(code == LZMA_MEM_ERROR) return "out of memory";
		return "the content is damaged";
	}

	class lzmaCodec : public byteCodec {
	public:
		lzmaCodec(const lzmaCodec&) = delete;
		lzmaCodec& operator=(const lzmaCodec&) = delete;
		~lzmaCodec() override { lzma_end(&stream); }

		progress step(std::string_view& input, room& output, bool isLast) override {
			if(started != LZMA_OK) return failedFor(reasonFor(started));
			stream.next_in = reinterpret_cast<const std::uint8_t*>(input.data());
			stream.avail_in = input.size();
			stream.next_out = reinterpret_cast<std::uint8_t*>(output.at);
			stream.avail_out = output.left;
			lzma_action action = LZMA_RUN;
			if(isLast) action = LZMA_FINISH;
			const lzma_ret code = lzma_code(&stream, action);
			input.remove_prefix(input.size() - stream.avail_in);
			output.take(output.left - stream.avail_out);
			if(code == LZMA_STREAM_END) return progress::done;
			if(code == LZMA_OK || code == LZMA_BUF_ERROR) return progress::going;
			return failedFor(reasonFor(code));
		}

	protected:
		lzmaCodec() = default;

		lzma_stream stream = LZMA_STREAM_INIT;
		lzma_ret started = LZMA_OK;
	};

	class lzmaReader : public lzmaCodec {
	public:
		lzmaReader() { started = lzma_auto_decoder(&stream, MOST_MEMORY, LZMA_CONCATENATED); }
	};

	class xzWriter : public lzmaCodec {
	public:
		xzWriter() { started = lzma_easy_encoder(&stream, LZMA_PRESET_DEFAULT, LZMA_CHECK_CRC64); }
	};

	class lzmaWriter : public lzmaCodec {
	public:
		lzmaWriter() {
			lzma_lzma_preset(&options, LZMA_PRESET_DEFAULT);
			started = lzma_alone_encoder(&stream, &options);
		}

	private:
		lzma_options_lzma options = {};
	};
}

byteCodecs::made byteCodecs::lzmaDecoder() {
	return std::make_unique<lzmaReader>();
}

byteCodecs::made byteCodecs::xzEncoder() {
	return std::make_unique<xzWriter>();
}

byteCodecs::made byteCodecs::lzmaEncoder() {
	return std::make_unique<lzmaWriter>();
}
