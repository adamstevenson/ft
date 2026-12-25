#include "documentReader.h"
#include "documentText.h"

#include <bit>
#include <cmath>
#include <utility>

namespace {
	// What msgpack and CBOR write alike.
	class packedReader : public documentReader {
	protected:
		using documentReader::documentReader;

		// The highest byte first, as both formats write numbers.
		std::uint64_t takeNumber(std::size_t width) {
			std::uint64_t number = 0;
			for(const char byte : take(width)) number = number << 8 | static_cast<unsigned char>(byte);
			return number;
		}

		bool takeIf(unsigned char expected) {
			if(rest.empty() || static_cast<unsigned char>(rest[0]) != expected) return false;
			rest.remove_prefix(1);
			return true;
		}

		Json takeText(std::uint64_t length) { return documentText::ofText(take(length)); }
		Json takeBytes(std::uint64_t length) { return documentText::ofBytes(take(length)); }
		Json takeFloat() { return documentText::ofReal(std::bit_cast<float>(static_cast<std::uint32_t>(takeNumber(4)))); }
		Json takeDouble() { return documentText::ofReal(std::bit_cast<double>(takeNumber(8))); }
	};

	class msgpackReader : public packedReader {
	public:
		explicit msgpackReader(std::string_view bytes) : packedReader("msgpack", bytes) {}

	private:
		std::optional<Json> takeValue() override {
			const auto kind = static_cast<unsigned>(takeNumber(1));
			if(!isSound) return nullptr;
			if(kind <= 0x7f) return static_cast<int>(kind);
			if(kind >= 0xe0) return static_cast<int>(kind) - 256;
			if(kind <= 0x8f) return opened({Json::object(), kind & 15});
			if(kind <= 0x9f) return opened({Json::list(), kind & 15});
			if(kind <= 0xbf) return takeText(kind & 31);
			if(kind >= 0xcc && kind <= 0xcf) return documentText::ofUnsigned(takeNumber(1U << (kind - 0xcc)));
			if(kind >= 0xd0 && kind <= 0xd3) return takeSigned(1U << (kind - 0xd0));
			if(kind >= 0xd4 && kind <= 0xd8) return takeExtension(1U << (kind - 0xd4));
			switch(kind) {
				case 0xc0: return nullptr;
				case 0xc2: return false;
				case 0xc3: return true;
				case 0xc4: return takeBytes(takeNumber(1));
				case 0xc5: return takeBytes(takeNumber(2));
				case 0xc6: return takeBytes(takeNumber(4));
				case 0xd9: return takeText(takeNumber(1));
				case 0xda: return takeText(takeNumber(2));
				case 0xdb: return takeText(takeNumber(4));
				case 0xc7: return takeExtension(takeNumber(1));
				case 0xc8: return takeExtension(takeNumber(2));
				case 0xc9: return takeExtension(takeNumber(4));
				case 0xca: return takeFloat();
				case 0xcb: return takeDouble();
				case 0xdc: return opened({Json::list(), takeNumber(2)});
				case 0xdd: return opened({Json::list(), takeNumber(4)});
				case 0xde: return opened({Json::object(), takeNumber(2)});
				case 0xdf: return opened({Json::object(), takeNumber(4)});
				default: return broken();
			}
		}

		Json takeSigned(std::size_t width) {
			const std::uint64_t number = takeNumber(width);
			const std::size_t unused = 64 - 8 * width;
			return static_cast<long long>(static_cast<std::int64_t>(number << unused) >> unused);
		}

		Json takeExtension(std::uint64_t length) {
			const Json type = takeSigned(1);
			return Json::object({{"extension", type}, {"data", documentText::inHex(take(length))}});
		}
	};

	// RFC 8949.
	class cborReader : public packedReader {
	public:
		explicit cborReader(std::string_view bytes) : packedReader("cbor", bytes) {}

	private:
		enum kind : unsigned { UNSIGNED, NEGATIVE, BYTES, TEXT, ARRAY, MAP, TAG, SIMPLE };
		static constexpr unsigned char BREAK = 0xff;
		static constexpr unsigned OPEN_LENGTH = 31;
		static constexpr unsigned IN_ONE_BYTE = 24;
		// Whether the value read next is what a tag for big numbers stands before, whose bytes are no text.
		bool isBigNumber = false;

		bool takeEndMark() override { return takeIf(BREAK); }

		std::optional<Json> takeValue() override {
			const bool isOfNumber = std::exchange(isBigNumber, false);
			const auto opening = static_cast<unsigned>(takeNumber(1));
			if(!isSound) return nullptr;
			const unsigned type = opening >> 5;
			const unsigned detail = opening & 31;
			if(type == SIMPLE) return takeSimple(detail);
			if(type == BYTES) return takeBinary(detail, isOfNumber);
			if(detail == OPEN_LENGTH) return takeOpen(type);
			const std::uint64_t argument = takeArgument(detail);
			switch(type) {
				case UNSIGNED: return documentText::ofUnsigned(argument);
				case NEGATIVE: return negative(argument);
				case ARRAY: return opened({Json::list(), argument});
				case MAP: return opened({Json::object(), argument});
				case TAG: return openedTag(argument);
				default: return takeText(argument);
			}
		}

		std::optional<Json> openedTag(std::uint64_t tag) {
			constexpr std::uint64_t BIG_NUMBER = 2;
			constexpr std::uint64_t NEGATIVE_BIG_NUMBER = 3;
			isBigNumber = tag == BIG_NUMBER || tag == NEGATIVE_BIG_NUMBER;
			return opened({.value = Json::object({{"tag", documentText::ofUnsigned(tag)}}), .left = 1, .key = "value"});
		}

		Json takeBinary(unsigned detail, bool isOfNumber) {
			std::string bytes;
			if(detail == OPEN_LENGTH) {
				bytes = takePieces(BYTES);
			} else {
				bytes = take(takeArgument(detail));
			}
			if(isOfNumber) return documentText::inHex(bytes);
			return documentText::ofBytes(bytes);
		}

		// The small number itself up to 23, else one, two, four or eight bytes hold it.
		std::uint64_t takeArgument(unsigned detail) {
			constexpr unsigned IN_EIGHT_BYTES = 27;
			if(detail < IN_ONE_BYTE) return detail;
			if(detail <= IN_EIGHT_BYTES) return takeNumber(1U << (detail - IN_ONE_BYTE));
			broken();
			return 0;
		}

		// -1 less the number.
		static Json negative(std::uint64_t number) {
			if(number <= static_cast<std::uint64_t>(INT64_MAX)) return -1 - static_cast<long long>(number);
			if(number == UINT64_MAX) return Json::bigNumber("-18446744073709551616");
			return Json::bigNumber("-" + std::to_string(number + 1));
		}

		Json takeSimple(unsigned detail) {
			constexpr unsigned FIRST_KNOWN = 20;
			if(detail < FIRST_KNOWN) return simple(detail);
			switch(detail) {
				case 20: return false;
				case 21: return true;
				case 22: return nullptr;
				case 23: return "undefined";
				case IN_ONE_BYTE: return takeLongSimple();
				case 25: return takeHalf();
				case 26: return takeFloat();
				case 27: return takeDouble();
				default: return broken();
			}
		}

		// A value that has no meaning yet.
		static Json simple(std::uint64_t number) {
			return "simple(" + std::to_string(number) + ")";
		}

		Json takeLongSimple() {
			constexpr std::uint64_t LEAST = 32;
			const std::uint64_t number = takeNumber(1);
			if(number < LEAST) return broken();
			return simple(number);
		}

		Json takeHalf() {
			constexpr unsigned SPECIAL_EXPONENT = 31;
			const auto half = static_cast<unsigned>(takeNumber(2));
			const unsigned exponent = half >> 10 & SPECIAL_EXPONENT;
			const unsigned fraction = half & 1023;
			double number = std::ldexp(fraction + 1024.0, static_cast<int>(exponent) - 25);
			if(exponent == 0) number = std::ldexp(fraction, -24);
			if(exponent == SPECIAL_EXPONENT) number = INFINITY;
			if(exponent == SPECIAL_EXPONENT && fraction != 0) number = NAN;
			if((half & 0x8000) != 0) number = -number;
			return documentText::ofReal(number);
		}

		// One that goes on until a break.
		std::optional<Json> takeOpen(unsigned type) {
			if(type == ARRAY) return opened({.value = Json::list(), .left = UINT64_MAX, .endsAtMark = true});
			if(type == MAP) return opened({.value = Json::object(), .left = UINT64_MAX, .endsAtMark = true});
			if(type == TEXT) return documentText::ofText(takePieces(TEXT));
			return broken();
		}

		// The bytes of a text or a byte string that comes in pieces, up to its break.
		std::string takePieces(unsigned type) {
			std::string whole;
			while(isSound && !takeIf(BREAK)) {
				const auto opening = static_cast<unsigned>(takeNumber(1));
				if(opening >> 5 != type || (opening & 31) == OPEN_LENGTH) broken();
				whole += take(takeArgument(opening & 31));
			}
			return whole;
		}
	};

	std::optional<std::string> encodedIf(const std::optional<Json>& document) {
		if(!document) return std::nullopt;
		return documentText::encoded(*document);
	}
}

std::optional<std::string> serialized::msgpackAsJson(const std::string& bytes) {
	return encodedIf(msgpackReader(bytes).document());
}

std::optional<std::string> serialized::cborAsJson(const std::string& bytes) {
	return encodedIf(cborReader(bytes).document());
}
