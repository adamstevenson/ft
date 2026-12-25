#include "jsonDocument.h"

#include "orderedMap.h"
#include "text.h"

#include <algorithm>
#include <array>
#include <limits>
#include <unordered_set>

namespace {
	// Fewer keys than this are compared with one another, which takes less time than a set of them.
	constexpr std::size_t MANY_KEYS = 16;

	bool repeatsOneOfManyKeys(yyjson_val* object) {
		std::unordered_set<std::string_view> seen;
		yyjson_obj_iter fields = yyjson_obj_iter_with(object);
		while(yyjson_val* key = yyjson_obj_iter_next(&fields)) {
			if(!seen.insert(jsonValue(key).text()).second) return true;
		}
		return false;
	}

	bool holdsRepeatedKey(yyjson_val* object) {
		if(yyjson_obj_size(object) >= MANY_KEYS) return repeatsOneOfManyKeys(object);
		std::array<std::string_view, MANY_KEYS> seen;
		auto end = seen.begin();
		yyjson_obj_iter fields = yyjson_obj_iter_with(object);
		while(yyjson_val* key = yyjson_obj_iter_next(&fields)) {
			const std::string_view name = jsonValue(key).text();
			if(std::find(seen.begin(), end, name) != end) return true;
			*end++ = name;
		}
		return false;
	}

	// What a list or an object holds, a key before its value. Of a key given twice it is the last value, where the key
	// first stood.
	std::vector<yyjson_val*> lastValuesIn(yyjson_val* container) {
		std::vector<yyjson_val*> held;
		yyjson_arr_iter items = yyjson_arr_iter_with(container);
		while(yyjson_val* item = yyjson_arr_iter_next(&items)) held.push_back(item);
		orderedMap<std::string_view, yyjson_val*> keys;
		yyjson_obj_iter fields = yyjson_obj_iter_with(container);
		while(yyjson_val* key = yyjson_obj_iter_next(&fields)) keys[jsonValue(key).text()] = key;
		for(const auto& [name, key] : keys) {
			held.push_back(key);
			held.push_back(yyjson_obj_iter_get_val(key));
		}
		return held;
	}

	// The value and all it holds without the repeated keys, one after the other as the library keeps them.
	std::vector<yyjson_val> withoutRepeatedKeys(yyjson_val* root) {
		struct step {
			// Nothing where the container that starts at the place ends.
			yyjson_val* value;
			std::size_t place;
		};
		std::vector<yyjson_val> kept;
		std::vector<step> pending = {{root, 0}};
		while(!pending.empty()) {
			const auto [value, place] = pending.back();
			pending.pop_back();
			if(value == nullptr) {
				kept[place].uni.ofs = (kept.size() - place) * sizeof(yyjson_val);
				continue;
			}
			kept.push_back(*value);
			if(!yyjson_is_ctn(value)) continue;
			const std::vector<yyjson_val*> held = lastValuesIn(value);
			if(yyjson_is_obj(value)) unsafe_yyjson_set_len(&kept.back(), held.size() / 2);
			pending.push_back({nullptr, kept.size() - 1});
			for(auto next = held.rbegin(); next != held.rend(); ++next) pending.push_back({*next, 0});
		}
		return kept;
	}
}

bool jsonValue::isBigNumber() const {
	constexpr std::uint64_t MOST = static_cast<std::uint64_t>(std::numeric_limits<long long>::max());
	return yyjson_is_raw(value) || (yyjson_is_uint(value) && yyjson_get_uint(value) > MOST);
}

double jsonValue::real() const {
	// The library leaves a number past its reals as it is written.
	if(yyjson_is_raw(value)) return text::toReal(std::string(yyjson_get_raw(value), yyjson_get_len(value)));
	return yyjson_get_num(value);
}

std::vector<jsonValue> jsonValue::items() const {
	std::vector<jsonValue> listed;
	listed.reserve(yyjson_arr_size(value));
	eachItem([&listed](jsonValue item) { listed.push_back(item); });
	return listed;
}

std::vector<std::pair<std::string_view, jsonValue>> jsonValue::fields() const {
	std::vector<std::pair<std::string_view, jsonValue>> listed;
	listed.reserve(yyjson_obj_size(value));
	eachField([&listed](std::string_view key, jsonValue item) { listed.emplace_back(key, item); });
	return listed;
}

jsonDocument jsonDocument::parse(std::string_view text) {
	jsonDocument parsed;
	parsed.read(text);
	if(!parsed.document) return parsed;
	parsed.dropsValues = parsed.repeatsKey();
	if(parsed.dropsValues) parsed.dropRepeatedKeys();
	return parsed;
}

void jsonDocument::read(std::string_view text) {
	yyjson_read_err error;
	// The library writes to the text only when a flag not given here lets it.
	char* const bytes = const_cast<char*>(text.data());
	document.reset(yyjson_read_opts(bytes, text.size(), YYJSON_READ_BIGNUM_AS_RAW, nullptr, &error));
	if(!document) reason = error.msg;
}

// The values left take the place of all there were. The library's own way to change a document,
// yyjson_mut_doc_imut_copy(), calls itself for each level.
void jsonDocument::dropRepeatedKeys() {
	yyjson_val* const first = yyjson_doc_get_root(document.get());
	const std::vector<yyjson_val> kept = withoutRepeatedKeys(first);
	std::copy(kept.begin(), kept.end(), first);
	document->val_read = kept.size();
}

// The values lie one after the other, each before what it holds.
bool jsonDocument::repeatsKey() const {
	yyjson_val* const first = yyjson_doc_get_root(document.get());
	const std::size_t count = yyjson_doc_get_val_count(document.get());
	for(yyjson_val* value = first; value < first + count; value++) {
		if(yyjson_is_obj(value) && holdsRepeatedKey(value)) return true;
	}
	return false;
}
