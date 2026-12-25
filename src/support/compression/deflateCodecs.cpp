#include "byteCodec.h"

#include <algorithm>
#include <climits>
#include <zlib.h>

namespace {
	// How zlib is told which wrapping the content has: its largest window, and what is added to it.
	constexpr int ZLIB_WINDOW = MAX_WBITS;
	constexpr int GZIP_WINDOW = MAX_WBITS + 16;
	constexpr int BARE_WINDOW = -MAX_WBITS;
	constexpr char GZIP_FIRST_BYTE = '\x1f';

	uInt shortened(std::size_t length) {
		return static_cast<uInt>(std::min<std::size_t>(length, UINT_MAX));
	}

	std::string reasonIn(const z_stream& stream) {
		if(stream.msg == nullptr) return "the content is damaged";
		return stream.msg;
	}

	// One call of inflate or deflate, with what it took and gave accounted for.
	template <typename call>
	int advance(z_stream& stream, std::string_view& input, byteCodec::room& output, call work) {
		stream.next_in = reinterpret_cast<Bytef*>(const_cast<char*>(input.data()));
		stream.avail_in = shortened(input.size());
		stream.next_out = reinterpret_cast<Bytef*>(output.at);
		stream.avail_out = shortened(output.left);
		const uInt given = stream.avail_in;
		const uInt offered = stream.avail_out;
		const int code = work();
		input.remove_prefix(given - stream.avail_in);
		output.take(offered - stream.avail_out);
		return code;
	}

	class inflater {
	public:
		explicit inflater(int window) { inflateInit2(&stream, window); }
		inflater(const inflater&) = delete;
		inflater& operator=(const inflater&) = delete;
		~inflater() { inflateEnd(&stream); }

		void restart() { inflateReset(&stream); }
		int advanced(std::string_view& input, byteCodec::room& output) {
			return advance(stream, input, output, [this]() { return inflate(&stream, Z_NO_FLUSH); });
		}
		std::string reason() const { return reasonIn(stream); }

	private:
		z_stream stream = {};
	};

	bool isGoing(int code) {
		return code == Z_OK || code == Z_BUF_ERROR;
	}

	class gzipReader : public memberDecoder {
	public:
		gzipReader() : memberDecoder(GZIP_FIRST_BYTE), content(GZIP_WINDOW) {}

	protected:
		progress decode(std::string_view& input, room& output) override {
			const int code = content.advanced(input, output);
			if(code == Z_STREAM_END) return progress::done;
			if(isGoing(code)) return progress::going;
			return failedFor(content.reason());
		}

		void startMember() override { content.restart(); }

	private:
		inflater content;
	};

	// zlib's own wrapping or none: a single stream, whose end is the end.
	class inflateReader : public byteCodec {
	public:
		explicit inflateReader(int window) : content(window) {}

		progress step(std::string_view& input, room& output, bool) override {
			const int code = content.advanced(input, output);
			if(code == Z_STREAM_END) return progress::done;
			if(isGoing(code)) return progress::going;
			return failedFor(content.reason());
		}

	private:
		inflater content;
	};

	class deflater : public byteCodec {
	public:
		explicit deflater(int window) {
			deflateInit2(&stream, Z_DEFAULT_COMPRESSION, Z_DEFLATED, window, MAX_MEM_LEVEL, Z_DEFAULT_STRATEGY);
		}
		deflater(const deflater&) = delete;
		deflater& operator=(const deflater&) = delete;
		~deflater() override { deflateEnd(&stream); }

		progress step(std::string_view& input, room& output, bool isLast) override {
			int flush = Z_NO_FLUSH;
			if(isLast) flush = Z_FINISH;
			const int code = advance(stream, input, output, [this, flush]() { return deflate(&stream, flush); });
			if(code == Z_STREAM_END) return progress::done;
			if(isGoing(code)) return progress::going;
			return failedFor(reasonIn(stream));
		}

	private:
		z_stream stream = {};
	};
}

byteCodecs::made byteCodecs::gzipDecoder() {
	return std::make_unique<gzipReader>();
}

byteCodecs::made byteCodecs::gzipEncoder() {
	return std::make_unique<deflater>(GZIP_WINDOW);
}

byteCodecs::made byteCodecs::zlibDecoder() {
	return std::make_unique<inflateReader>(ZLIB_WINDOW);
}

byteCodecs::made byteCodecs::zlibEncoder() {
	return std::make_unique<deflater>(ZLIB_WINDOW);
}

byteCodecs::made byteCodecs::deflateDecoder() {
	return std::make_unique<inflateReader>(BARE_WINDOW);
}

byteCodecs::made byteCodecs::deflateEncoder() {
	return std::make_unique<deflater>(BARE_WINDOW);
}
