#include "documentReader.h"
#include "documentText.h"
#include "text.h"

#include <cmath>

namespace {
	// What PHP's serialize() writes: a:2:{i:0;s:3:"one";i:1;b:1;}.
	class phpReader : public documentReader {
	public:
		explicit phpReader(std::string_view text) : documentReader("php", text) {}

	private:
		void expect(std::string_view expected) {
			if(take(expected.size()) != expected) broken();
		}

		std::string_view takeUntil(char end) {
			const std::size_t length = rest.find(end);
			if(length == text::npos) {
				broken();
				return {};
			}
			const std::string_view taken = take(length);
			take(1);
			return taken;
		}

		std::size_t takeCount() {
			const std::string_view digits = takeUntil(':');
			if(!text::isDigits(digits)) broken();
			return static_cast<std::size_t>(text::toInteger(digits));
		}

		// "3:"one"" with the length in bytes, so the text may hold quotes.
		std::string takeText() {
			const std::size_t length = takeCount();
			expect("\"");
			const std::string held(take(length));
			expect("\"");
			return held;
		}

		std::optional<Json> takeValue() override {
			const std::string_view opening = take(2);
			if(opening == "N;") return nullptr;
			if(opening == "b:") return takeTruth();
			if(opening == "i:") return takeInteger();
			if(opening == "d:") return takeReal();
			if(opening == "s:") {
				const Json held = documentText::ofText(takeText());
				expect(";");
				return held;
			}
			if(opening == "a:") return openedPairs(Json::object());
			if(opening == "O:") return openedObject();
			if(opening == "C:") return takeOwnFormat();
			if(opening == "E:") {
				const Json enumCase = documentText::ofText(takeText());
				expect(";");
				return text::replace(":", "::", enumCase.textView());
			}
			if(opening == "r:" || opening == "R:") return takeReference();
			return broken();
		}

		Json takeTruth() {
			const std::string_view digit = takeUntil(';');
			if(digit != "1" && digit != "0") return broken();
			return digit == "1";
		}

		Json takeReference() {
			const std::string_view number = takeUntil(';');
			if(!text::isDigits(number)) return broken();
			return "reference to value " + std::string(number);
		}

		Json takeInteger() {
			const std::string_view number = takeUntil(';');
			std::string_view digits = number;
			if(digits.starts_with('-') || digits.starts_with('+')) digits.remove_prefix(1);
			if(!text::isDigits(digits)) return broken();
			return text::toInteger(number);
		}

		Json takeReal() {
			const std::string_view digits = takeUntil(';');
			if(digits == "INF") return documentText::ofReal(INFINITY);
			if(digits == "-INF") return documentText::ofReal(-INFINITY);
			if(digits == "NAN") return documentText::ofReal(NAN);
			if(!text::isNumeric(digits)) return broken();
			return documentText::ofReal(text::toReal(digits));
		}

		// The pairs between { and } are to go into fields.
		std::optional<Json> openedPairs(Json fields) {
			const std::size_t count = takeCount();
			expect("{");
			return opened({std::move(fields), count});
		}

		// A private or protected property has its class or a * before its name, between two zero bytes.
		std::string nameOf(const Json& key) const override {
			const std::string name = documentText::keyOf(key);
			if(!text::startsWith(name, std::string_view("\0", 1))) return name;
			return name.substr(std::min(name.find('\0', 1), name.size() - 1) + 1);
		}

		// Of a private property its class, as a parent may have one of the same name.
		std::string ownerOf(const Json& key) const override {
			const Strings parts = text::split(std::string_view("\0", 1), documentText::keyOf(key), 3);
			if(parts.size() < 3 || !parts[0].empty()) return "";
			if(parts[1] == "*") return "protected";
			return parts[1];
		}

		// An array with the keys 0, 1, 2 ... is a list. An object has __class for its first key.
		Json closed(Json fields) override {
			expect("}");
			Json items = Json::list();
			for(const auto& [key, value] : std::as_const(fields).fields()) {
				if(key != std::to_string(items.size())) return fields;
				items.push(value);
			}
			return items;
		}

		std::optional<Json> openedObject() {
			Json fields = Json::object({{"__class", documentText::ofText(takeText())}});
			expect(":");
			return openedPairs(std::move(fields));
		}

		// A class that wrote its content in a format of its own.
		Json takeOwnFormat() {
			Json fields = Json::object({{"__class", documentText::ofText(takeText())}});
			expect(":");
			const std::size_t length = takeCount();
			expect("{");
			fields["__data"] = documentText::ofText(take(length));
			expect("}");
			return fields;
		}
	};
}

std::optional<std::string> serialized::phpAsJson(const std::string& text) {
	const std::optional<Json> document = phpReader(text).document();
	if(!document) return std::nullopt;
	return documentText::encoded(*document);
}
