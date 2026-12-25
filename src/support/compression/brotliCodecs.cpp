#include "byteCodec.h"

#include <brotli/decode.h>
#include <brotli/encode.h>

namespace {
	// The best that is not several times slower than the one below it.
	constexpr std::uint32_t QUALITY = 9;

	const std::uint8_t* bytesOf(std::string_view text) {
		return reinterpret_cast<const std::uint8_t*>(text.data());
	}

	class brotliReader : public byteCodec {
	public:
		brotliReader()
			: state(BrotliDecoderCreateInstance(nullptr, nullptr, nullptr), BrotliDecoderDestroyInstance) {}

		progress step(std::string_view& input, room& output, bool) override {
			std::size_t given = input.size();
			std::size_t space = output.left;
			const std::uint8_t* from = bytesOf(input);
			auto* to = reinterpret_cast<std::uint8_t*>(output.at);
			const BrotliDecoderResult code = BrotliDecoderDecompressStream(state.get(), &given, &from, &space, &to, nullptr);
			input.remove_prefix(input.size() - given);
			output.take(output.left - space);
			if(code == BROTLI_DECODER_RESULT_SUCCESS) return progress::done;
			if(code == BROTLI_DECODER_RESULT_ERROR) return failedFor("the content is damaged");
			return progress::going;
		}

	private:
		std::unique_ptr<BrotliDecoderState, decltype(&BrotliDecoderDestroyInstance)> state;
	};

	class brotliWriter : public byteCodec {
	public:
		brotliWriter()
			: state(BrotliEncoderCreateInstance(nullptr, nullptr, nullptr), BrotliEncoderDestroyInstance) {
			BrotliEncoderSetParameter(state.get(), BROTLI_PARAM_QUALITY, QUALITY);
		}

		progress step(std::string_view& input, room& output, bool isLast) override {
			std::size_t given = input.size();
			std::size_t space = output.left;
			const std::uint8_t* from = bytesOf(input);
			auto* to = reinterpret_cast<std::uint8_t*>(output.at);
			BrotliEncoderOperation operation = BROTLI_OPERATION_PROCESS;
			if(isLast) operation = BROTLI_OPERATION_FINISH;
			if(!BrotliEncoderCompressStream(state.get(), operation, &given, &from, &space, &to, nullptr)) {
				return failedFor("brotli failed");
			}
			input.remove_prefix(input.size() - given);
			output.take(output.left - space);
			if(BrotliEncoderIsFinished(state.get())) return progress::done;
			return progress::going;
		}

	private:
		std::unique_ptr<BrotliEncoderState, decltype(&BrotliEncoderDestroyInstance)> state;
	};
}

byteCodecs::made byteCodecs::brotliDecoder() {
	return std::make_unique<brotliReader>();
}

byteCodecs::made byteCodecs::brotliEncoder() {
	return std::make_unique<brotliWriter>();
}
