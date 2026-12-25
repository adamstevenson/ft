#pragma once
#include "orderedMap.h"
#include "text.h"

#include <initializer_list>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

struct yyjson_val;

// A JSON value, and the shape for data whose fields are only known at run time. An object keeps the
// order of its keys. Copies share their content until one of them is changed.
class Json {
public:
	using List = std::vector<Json>;
	using Object = orderedMap<std::string, Json>;

	// How encoded() writes a value. The default escapes / and every character outside ASCII.
	struct Style {
		bool pretty = false;
		bool bareSlashes = false;
		bool bareUnicode = false;
		// Bytes that are not UTF-8 become U+FFFD; without this they make the value unencodable.
		bool replacesInvalid = false;
		// 1.0 stays 1.0; without this it is 1.
		bool keepsZeroFraction = false;
	};
	// Slashes and characters as they are, the style of nearly every reply.
	static const Style PLAIN;
	static const Style PRETTY;

	Json() = default;
	Json(std::nullptr_t) {}
	Json(bool value) : content(value) {}
	Json(int value) : content(static_cast<long long>(value)) {}
	Json(long value) : content(static_cast<long long>(value)) {}
	Json(long long value) : content(value) {}
	Json(std::size_t value) : content(static_cast<long long>(value)) {}
	Json(double value) : content(value) {}
	Json(const char* value) : content(std::string(value)) {}
	Json(std::string value) : content(std::move(value)) {}
	Json(const Strings& values);
	Json(List values);
	Json(Object fields);

	static Json object(std::initializer_list<std::pair<std::string, Json>> fields = {});
	static Json list(std::initializer_list<Json> values = {});
	// A number past a long long or a double as the digits it is written in, which it is encoded as. It converts to
	// another type as the text of its digits does.
	static Json bigNumber(std::string digits);

	bool isNull() const { return std::holds_alternative<std::monostate>(content); }
	bool isBool() const { return std::holds_alternative<bool>(content); }
	bool isInteger() const { return std::holds_alternative<long long>(content); }
	bool isReal() const { return std::holds_alternative<double>(content); }
	bool isBigNumber() const { return std::holds_alternative<writtenDigits>(content); }
	bool isNumber() const { return isInteger() || isReal() || isBigNumber(); }
	bool isText() const { return std::holds_alternative<std::string>(content); }
	bool isList() const { return std::holds_alternative<std::shared_ptr<List>>(content); }
	bool isObject() const { return std::holds_alternative<std::shared_ptr<Object>>(content); }
	bool isContainer() const { return isList() || isObject(); }

	// The value as another type, converted the loose way: '' and 0 for what has no such reading, "1" for
	// true, the leading number of a text.
	std::string text() const;
	// A text without a copy of it; '' for a value of another type.
	std::string_view textView() const;
	long long integer() const;
	double real() const;
	// False for null, false, 0, '', '0' and an empty list or object.
	bool truthy() const;

	// The items or fields; empty for a value of another type.
	const List& items() const;
	const Object& fields() const;
	// Changes the value into an empty list or object first when it is neither.
	List& items();
	Object& fields();
	// A list's texts.
	Strings texts() const;

	std::size_t size() const;
	bool has(const std::string& key) const;
	// The field, or null for one that is not there.
	const Json& operator[](const std::string& key) const;
	Json& operator[](const std::string& key) { return fields()[key]; }
	const Json& operator[](const char* key) const { return (*this)[std::string(key)]; }
	Json& operator[](const char* key) { return fields()[key]; }
	const Json& at(std::size_t index) const;
	void push(Json value) { items().push_back(std::move(value)); }
	// This object with the fields of others added, each in place of one of the same name.
	Json with(const Json& others) const;

	// Same type and same value; an object's order counts.
	bool operator==(const Json& other) const;

	// Nothing for a value that holds bytes that are not UTF-8, unless the style replaces them.
	std::optional<std::string> encoded(const Style& style) const;
	// encoded(PLAIN), '' when it cannot be encoded.
	std::string plain() const;

	struct Parsed;
	static constexpr int ANY_DEPTH = std::numeric_limits<int>::max();
	// A text that nests deeper than mostLevels is refused as TOO_DEEP.
	static Parsed parse(std::string_view text, int mostLevels = 512);
	// A number too big for its type is a bigNumber(), where parse() rounds an integer to a real and refuses a real.
	static Parsed parseAsWritten(std::string_view text, int mostLevels = 512);

	// For jsonDocument: a value of the library as one of these, as parseAsWritten() reads it.
	static Json copyOf(yyjson_val* value);
	static constexpr const char* TOO_DEEP = "nested too deep";

private:
	struct writtenDigits {
		std::string text;

		bool operator==(const writtenDigits&) const = default;
	};

	// The list or the object that values share.
	template<typename Values> struct held;

	std::variant<std::monostate, bool, long long, double, std::string,
		std::shared_ptr<List>, std::shared_ptr<Object>, writtenDigits> content;

	// These leave the list or the object empty.
	static void takeContainers(List& items, List& taken);
	static void takeContainers(Object& fields, List& taken);
	// Nothing from content that another value shares, as that outlives this one.
	void giveContainers(List& taken);
};

struct Json::Parsed {
	Json value;
	// '' for a valid document: "unclosed string", "invalid UTF-8 encoding in string" ...
	std::string problem;

	bool isValid() const { return problem.empty(); }
};
