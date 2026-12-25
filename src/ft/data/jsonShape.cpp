#include "jsonShape.h"

#include "decimalOrder.h"
#include "ftReport.h"
#include "jsonPath.h"
#include "wording.h"

#include <algorithm>
#include <unordered_set>

namespace {
	using Values = jsonShape::Values;

	constexpr std::size_t KEYS_SHOWN = 40;
	constexpr long long ROWS_SHOWN = 300;
	constexpr std::size_t SAMPLE_WIDTH = 60;

	std::string sample(jsonValue value) {
		return utf8Text::clipped(jsonShape::encoded(value.copy()), SAMPLE_WIDTH);
	}

	Values ofType(const Values& values, std::string_view type) {
		Values matching;
		std::copy_if(values.begin(), values.end(), std::back_inserter(matching),
			[&](jsonValue value) { return jsonShape::type(value) == type; });
		return matching;
	}

	// Each type among the values with how many have it, in the order first met.
	orderedMap<std::string_view, long long> typeCounts(const Values& values) {
		orderedMap<std::string_view, long long> types;
		for(const jsonValue value : values) types[jsonShape::type(value)]++;
		return types;
	}

	// What the arrays hold, one after the other.
	Values itemsOf(const Values& arrays) {
		std::size_t count = 0;
		for(const jsonValue array : arrays) count += array.size();
		Values items;
		items.reserve(count);
		for(const jsonValue array : arrays) array.eachItem([&items](jsonValue item) { items.push_back(item); });
		return items;
	}

	std::string mixedHeadline(const Values& values, const std::vector<std::string_view>& types) {
		const std::string text = text::join(" or ", Strings(types.begin(), types.end()));
		const Values strings = ofType(values, "string");
		if(strings.empty()) return text;
		return text + ", e.g. " + sample(strings[0]);
	}

	std::string objectHeadline(const Values& objects) {
		orderedMap<std::string_view, bool> keys;
		for(const jsonValue object : objects) {
			object.eachField([&keys](std::string_view key, jsonValue) { keys[key] = true; });
		}
		return "object, " + quantity::of(keys.size(), "key", "keys");
	}

	std::string arrayHeadline(const Values& arrays) {
		if(arrays.size() > 1) {
			const auto [shortest, longest] = std::minmax_element(arrays.begin(), arrays.end(),
				[](jsonValue left, jsonValue right) { return left.size() < right.size(); });
			const long long least = static_cast<long long>(shortest->size());
			const long long most = static_cast<long long>(longest->size());
			if(least == most) return "arrays of " + quantity::of(least, "item", "items");
			return "arrays of " + std::to_string(least) + " to " + std::to_string(most) + " items";
		}
		const Values items = itemsOf(arrays);
		if(items.empty()) return "empty array";
		Strings parts;
		for(const auto& [type, count] : typeCounts(items)) {
			const std::string one(type);
			parts.push_back(quantity::of(count, one, one + "s"));
		}
		if(parts.size() == 1) return "array of " + parts[0];
		return "array of " + std::to_string(items.size()) + " (" + text::join(", ", parts) + ")";
	}

	std::string stringHeadline(const Values& strings) {
		if(strings.size() == 1) return "string " + sample(strings[0]);
		std::unordered_set<std::string_view> distinct;
		distinct.reserve(strings.size());
		for(const jsonValue string : strings) distinct.insert(string.text());
		return "string, " + std::to_string(distinct.size()) + " distinct, e.g. " + sample(strings[0]);
	}

	bool isLess(jsonValue left, jsonValue right) {
		if(left.isInteger() && right.isInteger()) return left.integer() < right.integer();
		// A big number may differ from another only in digits that a double does not hold.
		if((left.isBigNumber() || right.isBigNumber()) && left.real() == right.real()) {
			return decimalOrder::of(jsonShape::encoded(left.copy()), jsonShape::encoded(right.copy())) < 0;
		}
		return left.real() < right.real();
	}

	std::string numberHeadline(const Values& numbers) {
		const std::string least = sample(*std::min_element(numbers.begin(), numbers.end(), isLess));
		const std::string most = sample(*std::max_element(numbers.begin(), numbers.end(), isLess));
		if(least == most) return "number " + least;
		return "number " + least + " to " + most;
	}

	std::string booleanHeadline(const Values& booleans) {
		if(booleans.size() == 1) return "boolean " + sample(booleans[0]);
		const auto trues = std::count_if(booleans.begin(), booleans.end(),
			[](jsonValue boolean) { return boolean.isTrue(); });
		return "boolean (" + std::to_string(trues) + " true, "
			+ std::to_string(static_cast<long long>(booleans.size()) - trues) + " false)";
	}

	std::string placeName(const std::string& path) {
		if(path.empty()) return "the top level";
		return path;
	}
}

void jsonShape::emitChildren(const Values& values, const std::string& path, long long level) {
	const Values objects = ofType(values, "object");
	if(!objects.empty()) emitKeys(objects, path, level);
	const Values arrays = ofType(values, "array");
	if(!arrays.empty()) emitItems(arrays, path, level);
}

void jsonShape::finish() const {
	if(!cut) return;
	ftReport::note("the shape stops at " + std::to_string(ROWS_SHOWN) + " rows; lower depth, or read one part with path");
}

std::string jsonShape::headline(const Values& values) {
	const std::vector<std::string_view> types = typeCounts(values).keys();
	if(types.size() > 1) return mixedHeadline(values, types);
	if(types[0] == "object") return objectHeadline(values);
	if(types[0] == "array") return arrayHeadline(values);
	if(types[0] == "string") return stringHeadline(values);
	if(types[0] == "number") return numberHeadline(values);
	if(types[0] == "boolean") return booleanHeadline(values);
	return "null";
}

std::string_view jsonShape::type(jsonValue value) {
	if(value.isObject()) return "object";
	if(value.isList()) return "array";
	if(value.isText()) return "string";
	if(value.isBool()) return "boolean";
	if(value.isNull()) return "null";
	return "number";
}

std::string jsonShape::encoded(const Json& value, const Json::Style& style) {
	Json::Style replacing = style;
	replacing.replacesInvalid = true;
	return value.encoded(replacing).value_or("");
}

void jsonShape::emitKeys(const Values& objects, const std::string& path, long long level) {
	orderedMap<std::string_view, Values> byKey;
	for(const jsonValue object : objects) {
		object.eachField([&byKey](std::string_view key, jsonValue value) { byKey[key].push_back(value); });
	}
	std::size_t shown = 0;
	for(const auto& [key, values] : byKey) {
		if(shown == KEYS_SHOWN) break;
		std::string note;
		if(values.size() < objects.size()) {
			note = " (in " + std::to_string(values.size()) + " of " + std::to_string(objects.size()) + ")";
		}
		emitValue(values, jsonPath::keyPath(path, key), std::string(key), level, note);
		shown++;
	}
	if(byKey.size() > KEYS_SHOWN) {
		ftReport::note(quantity::of(byKey.size() - KEYS_SHOWN, "more key", "more keys") + " in " + placeName(path));
	}
}

void jsonShape::emitItems(const Values& arrays, const std::string& path, long long level) {
	const Values items = itemsOf(arrays);
	if(!items.empty()) emitValue(items, path + "[*]", "[*]", level, "");
}

// Shown: the name and headline, indented by level. Data: the value's path and headline.
void jsonShape::emitValue(const Values& values, const std::string& path, const std::string& name, long long level,
	const std::string& note) {
	if(emitted >= ROWS_SHOWN) {
		cut = true;
		return;
	}
	const std::string valueHeadline = headline(values);
	ftReport::row(text::repeat("  ", level) + name + ": " + valueHeadline + note + "\n",
		path + "\t" + valueHeadline + "\n");
	emitted++;
	if(level < depth) emitChildren(values, path, level + 1);
}
