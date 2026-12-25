#include "byteCodec.h"

#include "skippableFrame.h"

#include <zstd.h>

namespace {
	constexpr char FIRST_BYTE = '\x28';

	class zstdReader : public memberDecoder {
	public:
		zstdReader() : memberDecoder(FIRST_BYTE), context(ZSTD_createDCtx(), ZSTD_freeDCtx) {}

	protected:
		// The library passes over a skippable frame itself.
		bool startsMember(char first) const override {
			return memberDecoder::startsMember(first) || skippableFrame::mayStartWith(first);
		}

		progress decode(std::string_view& input, room& output) override {
			ZSTD_inBuffer from = {input.data(), input.size(), 0};
			ZSTD_outBuffer to = {output.at, output.left, 0};
			const std::size_t code = ZSTD_decompressStream(context.get(), &to, &from);
			input.remove_prefix(from.pos);
			output.take(to.pos);
			if(ZSTD_isError(code)) return failedFor(ZSTD_getErrorName(code));
			if(code == 0) return progress::done;
			return progress::going;
		}

		void startMember() override { ZSTD_DCtx_reset(context.get(), ZSTD_reset_session_only); }

	private:
		std::unique_ptr<ZSTD_DCtx, decltype(&ZSTD_freeDCtx)> context;
	};

	class zstdWriter : public byteCodec {
	public:
		zstdWriter() : context(ZSTD_createCCtx(), ZSTD_freeCCtx) {
			ZSTD_CCtx_setParameter(context.get(), ZSTD_c_checksumFlag, 1);
		}

		progress step(std::string_view& input, room& output, bool isLast) override {
			ZSTD_inBuffer from = {input.data(), input.size(), 0};
			ZSTD_outBuffer to = {output.at, output.left, 0};
			ZSTD_EndDirective directive = ZSTD_e_continue;
			if(isLast) directive = ZSTD_e_end;
			const std::size_t code = ZSTD_compressStream2(context.get(), &to, &from, directive);
			input.remove_prefix(from.pos);
			output.take(to.pos);
			if(ZSTD_isError(code)) return failedFor(ZSTD_getErrorName(code));
			if(isLast && code == 0) return progress::done;
			return progress::going;
		}

	private:
		std::unique_ptr<ZSTD_CCtx, decltype(&ZSTD_freeCCtx)> context;
	};
}

byteCodecs::made byteCodecs::zstdDecoder() {
	return std::make_unique<zstdReader>();
}

byteCodecs::made byteCodecs::zstdEncoder() {
	return std::make_unique<zstdWriter>();
}
