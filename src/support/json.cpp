#include "json.h"

#include "encoding.h"
#include "numbers.h"
#include "shallowStack.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <yyjson/yyjson.h>

const Json::Style Json::PLAIN{false, true, true, false};
const Json::Style Json::PRETTY{true, true, true, false};

namespace {
	const Json NOTHING;
	const Json::List NO_ITEMS;
	const Json::Object NO_FIELDS;

	// The bytes from this offset that a JSON string holds as they are: ASCII but for " \ / and control codes.
	std::size_t plainRun(std::string_view text, std::size_t at) {
		std::size_t end = at;
		while(end < text.size()) {
			const unsigned char byte = static_cast<unsigned char>(text[end]);
			if(byte < 0x20 || byte >= 0x80 || byte == '"' || byte == '\\' || byte == '/') break;
			end++;
		}
		return end - at;
	}

	// What becomes of an integer past a long long, and of a real past a double.
	enum class bigNumbers {
		ROUNDED,
		DIGITS
	};

	Json scalarOf(yyjson_val* read, bigNumbers kept) {
		if(yyjson_is_raw(read)) return Json::bigNumber(std::string(yyjson_get_raw(read), yyjson_get_len(read)));
		if(yyjson_is_str(read)) return Json(std::string(yyjson_get_str(read), yyjson_get_len(read)));
		if(yyjson_is_bool(read)) return Json(yyjson_get_bool(read));
		if(yyjson_is_sint(read)) return Json(static_cast<long long>(yyjson_get_sint(read)));
		if(yyjson_is_uint(read)) {
			const std::uint64_t number = yyjson_get_uint(read);
			if(number <= static_cast<std::uint64_t>(std::numeric_limits<long long>::max())) {
				return Json(static_cast<long long>(number));
			}
			if(kept == bigNumbers::ROUNDED) return Json(static_cast<double>(number));
			return Json::bigNumber(std::to_string(number));
		}
		if(yyjson_is_real(read)) return Json(yyjson_get_real(read));
		return Json();
	}

	// Makes a Json of what the library read, with the containers that are not full yet on a stack of its own.
	class libraryCopy {
	public:
		libraryCopy(bigNumbers kept, int mostLevels) : kept(kept), mostLevels(static_cast<std::size_t>(mostLevels)) {}

		Json::Parsed of(yyjson_val* read) {
			Json::Parsed parsed;
			if(yyjson_is_ctn(read)) {
				open(parsed.value, read);
			} else {
				parsed.value = scalarOf(read, kept);
			}
			while(!unfilled.empty() && !isTooDeep) fillInnermost();
			if(isTooDeep) return {Json(), Json::TOO_DEEP};
			return parsed;
		}

	private:
		// It holds pointers to a list or an object that was given its full size at once, so its values stay in place.
		struct container {
			Json::List* items;
			Json::Object* fields;
			yyjson_val* next;
			std::size_t left;
		};

		bigNumbers kept;
		std::size_t mostLevels;
		shallowStack<container> unfilled;
		bool isTooDeep = false;

		void open(Json& value, yyjson_val* read) {
			isTooDeep = unfilled.size() == mostLevels;
			if(isTooDeep) return;
			const std::size_t size = yyjson_get_len(read);
			yyjson_val* const first = unsafe_yyjson_get_first(read);
			// The place of a key given twice has the value of the first.
			if(!value.isNull()) value = Json();
			if(yyjson_is_arr(read)) {
				Json::List& items = value.items();
				items.reserve(size);
				unfilled.push({&items, nullptr, first, size});
			} else {
				Json::Object& fields = value.fields();
				fields.reserve(size);
				unfilled.push({nullptr, &fields, first, size});
			}
		}

		// Up to the next container it holds, or to its end.
		void fillInnermost() {
			if(unfilled.top().items != nullptr) {
				fillItems(unfilled.top());
			} else {
				fillFields(unfilled.top());
			}
		}

		void fillItems(container list) {
			while(list.left > 0) {
				yyjson_val* const read = list.next;
				list.next = unsafe_yyjson_get_next(read);
				list.left--;
				if(yyjson_is_ctn(read)) {
					unfilled.top() = list;
					open(list.items->emplace_back(), read);
					return;
				}
				list.items->push_back(scalarOf(read, kept));
			}
			unfilled.pop();
		}

		void fillFields(container object) {
			while(object.left > 0) {
				yyjson_val* const key = object.next;
				yyjson_val* const read = unsafe_yyjson_get_next(key);
				object.next = unsafe_yyjson_get_next(read);
				object.left--;
				Json& value = (*object.fields)[std::string(yyjson_get_str(key), yyjson_get_len(key))];
				if(yyjson_is_ctn(read)) {
					unfilled.top() = object;
					open(value, read);
					return;
				}
				value = scalarOf(read, kept);
			}
			unfilled.pop();
		}
	};

	class jsonWriter {
	public:
		explicit jsonWriter(const Json::Style& style) : style(style) {}

		bool add(const Json& value) {
			if(!value.isContainer()) return addScalar(value);
			open(value);
			while(!unfinished.empty()) {
				if(!addInnermost()) return false;
			}
			return true;
		}

		std::string written;

	private:
		// What is still to be written of a list or an object.
		struct container {
			const Json* item;
			const Json::Object::Entry* field;
			std::size_t left;
			bool isStarted;
			char end;
		};

		Json::Style style;
		shallowStack<container> unfinished;

		bool addScalar(const Json& value) {
			if(value.isNull()) {
				written += "null";
			} else if(value.isBool()) {
				addBool(value.truthy());
			} else if(value.isInteger()) {
				written += std::to_string(value.integer());
			} else if(value.isReal()) {
				if(!std::isfinite(value.real())) return false;
				written += realText(value.real());
			} else if(value.isBigNumber()) {
				written += value.text();
			} else {
				return addText(value.textView());
			}
			return true;
		}

		void open(const Json& value) {
			if(value.isList()) {
				written += '[';
				unfinished.push({value.items().data(), nullptr, value.size(), false, ']'});
			} else {
				written += '{';
				unfinished.push({nullptr, std::to_address(value.fields().begin()), value.size(), false, '}'});
			}
		}

		// Up to the next container it holds, or to its end.
		bool addInnermost() {
			container innermost = unfinished.top();
			while(innermost.left > 0) {
				if(innermost.isStarted) written += ',';
				breakLine();
				const Json* value = innermost.item;
				if(innermost.end == ']') {
					innermost.item++;
				} else {
					if(!addKey(innermost.field->first)) return false;
					value = &innermost.field->second;
					innermost.field++;
				}
				innermost.left--;
				innermost.isStarted = true;
				if(value->isContainer()) {
					unfinished.top() = innermost;
					open(*value);
					return true;
				}
				if(!addScalar(*value)) return false;
			}
			unfinished.pop();
			if(innermost.isStarted) breakLine();
			written += innermost.end;
			return true;
		}

		bool addKey(const std::string& key) {
			if(!addText(key)) return false;
			written += ':';
			if(style.pretty) written += ' ';
			return true;
		}

		std::string realText(double value) const {
			const std::string shown = numbers::exact(value);
			if(!style.keepsZeroFraction || shown.find_first_of(".e") != std::string::npos) return shown;
			return shown + ".0";
		}

		void addBool(bool value) {
			if(value) {
				written += "true";
			} else {
				written += "false";
			}
		}

		void breakLine() {
			if(!style.pretty) return;
			written += '\n';
			written.append(unfinished.size() * 4, ' ');
		}

		bool addText(std::string_view text) {
			written += '"';
			std::size_t at = 0;
			while(at < text.size()) {
				const std::size_t plain = plainRun(text, at);
				written += text.substr(at, plain);
				at += plain;
				if(at == text.size()) break;
				const unsigned char byte = static_cast<unsigned char>(text[at]);
				if(byte < 0x80) {
					addAscii(text[at]);
					at++;
					continue;
				}
				const std::size_t length = encoding::characterLength(text, at);
				if(length == 0) {
					if(!style.replacesInvalid) return false;
					addCharacter("\xEF\xBF\xBD");
					at += encoding::brokenLength(text, at);
					continue;
				}
				addCharacter(text.substr(at, length));
				at += length;
			}
			written += '"';
			return true;
		}

		void addAscii(char character) {
			constexpr std::string_view special = "\"\\\b\f\n\r\t";
			constexpr std::string_view letters = "\"\\bfnrt";
			const std::size_t known = special.find(character);
			if(known != text::npos) {
				written += '\\';
				written += letters[known];
				return;
			}
			if(character == '/' && !style.bareSlashes) written += '\\';
			if(static_cast<unsigned char>(character) < 0x20) {
				addUnit(static_cast<unsigned char>(character));
				return;
			}
			written += character;
		}

		// U+2028 and U+2029 stay escaped: JavaScript reads them as line ends.
		void addCharacter(std::string_view character) {
			const char32_t codePoint = encoding::codePointAt(character, 0);
			if(style.bareUnicode && codePoint != 0x2028 && codePoint != 0x2029) {
				written += character;
				return;
			}
			if(codePoint < 0x10000) {
				addUnit(codePoint);
				return;
			}
			addUnit(0xD800 + ((codePoint - 0x10000) >> 10));
			addUnit(0xDC00 + ((codePoint - 0x10000) & 0x3FF));
		}

		void addUnit(char32_t unit) {
			written += text::format("\\u%04x", static_cast<unsigned>(unit));
		}
	};
}

// It frees what it holds a container at a time. Left to themselves they would free each other from inside their
// destructors, which takes some of the stack for each level.
template<typename Values>
struct Json::held : Values {
	held() = default;
	explicit held(Values values) : Values(std::move(values)) {}

	~held() {
		List nested;
		takeContainers(*this, nested);
		while(!nested.empty()) {
			Json container = std::move(nested.back());
			nested.pop_back();
			container.giveContainers(nested);
		}
	}
};

void Json::takeContainers(List& items, List& taken) {
	for(Json& item : items) {
		if(item.isContainer()) taken.push_back(std::move(item));
	}
	items.clear();
}

void Json::takeContainers(Object& fields, List& taken) {
	for(auto& [key, value] : fields) {
		if(value.isContainer()) taken.push_back(std::move(value));
	}
	fields.clear();
}

void Json::giveContainers(List& taken) {
	const auto* list = std::get_if<std::shared_ptr<List>>(&content);
	if(list != nullptr && list->use_count() == 1) takeContainers(**list, taken);
	const auto* object = std::get_if<std::shared_ptr<Object>>(&content);
	if(object != nullptr && object->use_count() == 1) takeContainers(**object, taken);
}

Json::Json(const Strings& values) {
	List list;
	list.reserve(values.size());
	for(const std::string& value : values) list.emplace_back(value);
	content = std::make_shared<held<List>>(std::move(list));
}

Json::Json(List values) : content(std::make_shared<held<List>>(std::move(values))) {}

Json::Json(Object fields) : content(std::make_shared<held<Object>>(std::move(fields))) {}

Json Json::object(std::initializer_list<std::pair<std::string, Json>> fields) {
	Object object;
	for(const auto& [key, value] : fields) object[key] = value;
	return Json(std::move(object));
}

Json Json::list(std::initializer_list<Json> values) {
	return Json(List(values));
}

Json Json::bigNumber(std::string digits) {
	Json number;
	number.content = writtenDigits{std::move(digits)};
	return number;
}

std::string Json::text() const {
	if(isText()) return std::get<std::string>(content);
	if(isBigNumber()) return std::get<writtenDigits>(content).text;
	if(isInteger()) return std::to_string(std::get<long long>(content));
	if(isReal()) return numbers::shown(std::get<double>(content));
	if(isBool() && std::get<bool>(content)) return "1";
	return "";
}

std::string_view Json::textView() const {
	if(!isText()) return "";
	return std::get<std::string>(content);
}

namespace {
	// Without its fraction. A number past the range becomes the end of the range, as a cast of it is undefined.
	long long nearestInteger(double real) {
		constexpr double PAST_MOST = 0x1p63;
		if(std::isnan(real)) return 0;
		if(real >= PAST_MOST) return std::numeric_limits<long long>::max();
		if(real < -PAST_MOST) return std::numeric_limits<long long>::min();
		return static_cast<long long>(real);
	}
}

long long Json::integer() const {
	if(isInteger()) return std::get<long long>(content);
	if(isReal()) return nearestInteger(std::get<double>(content));
	if(isText() || isBigNumber()) return text::toInteger(text());
	if(truthy()) return 1;
	return 0;
}

double Json::real() const {
	if(isReal()) return std::get<double>(content);
	if(isText() || isBigNumber()) return text::toReal(text());
	return static_cast<double>(integer());
}

bool Json::truthy() const {
	if(isBool()) return std::get<bool>(content);
	if(isInteger()) return std::get<long long>(content) != 0;
	if(isReal()) return std::get<double>(content) != 0;
	if(isText()) return !std::get<std::string>(content).empty() && std::get<std::string>(content) != "0";
	return isBigNumber() || size() > 0;
}

const Json::List& Json::items() const {
	if(!isList()) return NO_ITEMS;
	return *std::get<std::shared_ptr<List>>(content);
}

const Json::Object& Json::fields() const {
	if(!isObject()) return NO_FIELDS;
	return *std::get<std::shared_ptr<Object>>(content);
}

Json::List& Json::items() {
	if(!isList()) content = std::make_shared<held<List>>();
	std::shared_ptr<List>& list = std::get<std::shared_ptr<List>>(content);
	if(list.use_count() > 1) list = std::make_shared<held<List>>(*list);
	return *list;
}

Json::Object& Json::fields() {
	if(!isObject()) content = std::make_shared<held<Object>>();
	std::shared_ptr<Object>& object = std::get<std::shared_ptr<Object>>(content);
	if(object.use_count() > 1) object = std::make_shared<held<Object>>(*object);
	return *object;
}

Strings Json::texts() const {
	Strings listed;
	for(const Json& item : items()) listed.push_back(item.text());
	return listed;
}

Json Json::with(const Json& others) const {
	Json joined = *this;
	for(const auto& [name, value] : others.fields()) joined[name] = value;
	return joined;
}

std::size_t Json::size() const {
	if(isList()) return items().size();
	return fields().size();
}

bool Json::has(const std::string& key) const {
	return fields().has(key);
}

const Json& Json::operator[](const std::string& key) const {
	const Json* found = fields().find(key);
	if(found == nullptr) return NOTHING;
	return *found;
}

const Json& Json::at(std::size_t index) const {
	if(index >= items().size()) return NOTHING;
	return items()[index];
}

namespace {
	// Compares what containers hold, with those still to compare on a stack of its own.
	class containerComparison {
	public:
		bool areSame(const Json& left, const Json& right) {
			pending.push({&left, &right});
			while(!pending.empty()) {
				const auto [one, other] = pending.top();
				pending.pop();
				if(!holdSame(*one, *other)) return false;
			}
			return true;
		}

	private:
		shallowStack<std::pair<const Json*, const Json*>> pending;

		// Nested containers of one type pass here and are compared later.
		bool holdSame(const Json& left, const Json& right) {
			if(left.isList() != right.isList()) return false;
			if(left.isList()) {
				const Json::List& items = left.items();
				const Json::List& others = right.items();
				return std::equal(items.begin(), items.end(), others.begin(), others.end(),
					[this](const Json& one, const Json& other) { return passes(one, other); });
			}
			const Json::Object& fields = left.fields();
			const Json::Object& others = right.fields();
			return std::equal(fields.begin(), fields.end(), others.begin(), others.end(),
				[this](const Json::Object::Entry& one, const Json::Object::Entry& other) {
					return one.first == other.first && passes(one.second, other.second);
				});
		}

		bool passes(const Json& one, const Json& other) {
			if(!one.isContainer() || !other.isContainer()) return one == other;
			pending.push({&one, &other});
			return true;
		}
	};
}

bool Json::operator==(const Json& other) const {
	if(isContainer() && other.isContainer()) return containerComparison().areSame(*this, other);
	return content == other.content;
}

std::optional<std::string> Json::encoded(const Style& style) const {
	jsonWriter writer(style);
	if(!writer.add(*this)) return std::nullopt;
	return std::move(writer.written);
}

std::string Json::plain() const {
	return encoded(PLAIN).value_or("");
}

namespace {
	Json::Parsed parsedWith(bigNumbers kept, std::string_view text, int mostLevels) {
		yyjson_read_flag flag = YYJSON_READ_BIGNUM_AS_RAW;
		if(kept == bigNumbers::ROUNDED) flag = YYJSON_READ_NOFLAG;
		yyjson_read_err error;
		// The library writes to the text only when a flag not given here lets it.
		char* const bytes = const_cast<char*>(text.data());
		yyjson_doc* document = yyjson_read_opts(bytes, text.size(), flag, nullptr, &error);
		if(document == nullptr) return {Json(), error.msg};
		Json::Parsed parsed = libraryCopy(kept, mostLevels).of(yyjson_doc_get_root(document));
		yyjson_doc_free(document);
		return parsed;
	}
}

Json Json::copyOf(yyjson_val* value) {
	return libraryCopy(bigNumbers::DIGITS, ANY_DEPTH).of(value).value;
}

Json::Parsed Json::parse(std::string_view text, int mostLevels) {
	return parsedWith(bigNumbers::ROUNDED, text, mostLevels);
}

Json::Parsed Json::parseAsWritten(std::string_view text, int mostLevels) {
	return parsedWith(bigNumbers::DIGITS, text, mostLevels);
}
