#pragma once
#include "json.h"

#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>
#include <yyjson/yyjson.h>

// One value of a jsonDocument, where the parser put it. It must not outlive the document.
class jsonValue {
public:
	// A value that is not there: of no type, without items or fields.
	jsonValue() = default;
	explicit jsonValue(yyjson_val* value) : value(value) {}

	bool exists() const { return value != nullptr; }
	bool isNull() const { return yyjson_is_null(value); }
	bool isBool() const { return yyjson_is_bool(value); }
	bool isInteger() const { return yyjson_is_int(value) && !isBigNumber(); }
	// A number past a long long or a double, whose digits copy() keeps.
	bool isBigNumber() const;
	bool isText() const { return yyjson_is_str(value); }
	bool isList() const { return yyjson_is_arr(value); }
	bool isObject() const { return yyjson_is_obj(value); }

	bool isTrue() const { return yyjson_is_true(value); }
	long long integer() const { return static_cast<long long>(yyjson_get_sint(value)); }
	double real() const;
	// '' for a value that is no text.
	std::string_view text() const {
		if(!isText()) return {};
		return {yyjson_get_str(value), yyjson_get_len(value)};
	}

	// How many items or fields it has.
	std::size_t size() const { return yyjson_get_len(value) * yyjson_is_ctn(value); }
	// The items of a list, the fields of an object in order; none for any other value.
	std::vector<jsonValue> items() const;
	std::vector<std::pair<std::string_view, jsonValue>> fields() const;
	// Calls visit(item), or visit(key, value), for each of them without making a list first.
	template<typename Visit> void eachItem(Visit visit) const {
		yyjson_arr_iter items = yyjson_arr_iter_with(value);
		while(yyjson_val* item = yyjson_arr_iter_next(&items)) visit(jsonValue(item));
	}
	template<typename Visit> void eachField(Visit visit) const {
		yyjson_obj_iter fields = yyjson_obj_iter_with(value);
		while(yyjson_val* key = yyjson_obj_iter_next(&fields)) {
			visit(jsonValue(key).text(), jsonValue(yyjson_obj_iter_get_val(key)));
		}
	}
	jsonValue at(std::size_t index) const { return jsonValue(yyjson_arr_get(value, index)); }
	jsonValue find(std::string_view key) const { return jsonValue(yyjson_obj_getn(value, key.data(), key.size())); }

	// The same as a value of its own.
	Json copy() const { return Json::copyOf(value); }

private:
	yyjson_val* value = nullptr;
};

// A JSON text read once and looked at in place. For a large document that takes a fraction of the time and memory of
// a Json, which holds a copy of each value.
class jsonDocument {
public:
	// Of a key an object has twice, the last value counts.
	static jsonDocument parse(std::string_view text);

	// '' for a valid document, else the reason, as in Json::Parsed.
	const std::string& problem() const { return reason; }
	// Whether the text gives an object a key twice, so that a value of it is not here.
	bool hadRepeatedKey() const { return dropsValues; }
	jsonValue root() const { return jsonValue(yyjson_doc_get_root(document.get())); }

private:
	struct release {
		void operator()(yyjson_doc* document) const { yyjson_doc_free(document); }
	};

	std::unique_ptr<yyjson_doc, release> document;
	std::string reason;
	bool dropsValues = false;

	void read(std::string_view text);
	bool repeatsKey() const;
	void dropRepeatedKeys();
};
