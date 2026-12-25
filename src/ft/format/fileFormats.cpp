#include "fileFormats.h"

#include "files.h"
#include "regex.h"

#include <algorithm>
#include <unordered_map>

namespace {
	// Enough for a #! line and the opening tag below it.
	constexpr std::size_t SNIFFED_BYTES = 4096;

	class unknownFormat : public fileFormat {
	public:
		Strings extensions() const override { return {}; }

	protected:
		std::string declaration() const override { return R"(\b(?:function|class|def)\s+{name}\b)"; }
		std::string outlined() const override { return R"(^\s*(?:function|class|def)\b|^#{1,6}\s)"; }
	};

	const fileFormat& unknown() {
		static const unknownFormat format;
		return format;
	}

	std::unordered_map<std::string, const fileFormat*> byExtension() {
		std::unordered_map<std::string, const fileFormat*> formats;
		for(const auto& format : fileFormats::all()) {
			for(const std::string& extension : format->extensions()) formats.emplace(extension, format.get());
		}
		return formats;
	}

	using pathRule = std::string (fileFormat::*)() const;

	const fileFormat* byPath(const std::string& path, pathRule rule) {
		for(const auto& format : fileFormats::all()) {
			const std::string pattern = (format.get()->*rule)();
			if(!pattern.empty() && regex::matches(pattern, path)) return format.get();
		}
		return nullptr;
	}
}

const fileFormats::list& fileFormats::all() {
	static const list formats = [] {
		list added;
		formatKinds::addScripts(added);
		formatKinds::addCompiled(added);
		formatKinds::addPages(added);
		formatKinds::addData(added);
		formatKinds::addServers(added);
		return added;
	}();
	return formats;
}

const fileFormat& fileFormats::of(const std::string& path) {
	if(const fileFormat* format = named(path)) return *format;
	if(!files::extensionOf(path).empty()) return unknown();
	return begunBy(files::readPart(path, 0, SNIFFED_BYTES).value_or(""));
}

const fileFormat& fileFormats::of(const std::string& path, std::string_view content) {
	if(const fileFormat* format = named(path)) return *format;
	if(!files::extensionOf(path).empty()) return unknown();
	return begunBy(content);
}

const fileFormat* fileFormats::named(const std::string& path) {
	static const std::unordered_map<std::string, const fileFormat*> formats = byExtension();
	if(const fileFormat* format = byPath(path, &fileFormat::narrowerPath)) return format;
	const auto found = formats.find(text::lower(files::extensionOf(path)));
	if(found != formats.end()) return found->second;
	return byPath(path, &fileFormat::pathPattern);
}

const fileFormat& fileFormats::begunBy(std::string_view content) {
	if(content.starts_with("#!")) {
		const std::string_view firstLine = content.substr(0, content.find('\n'));
		for(const auto& format : all()) {
			const std::string pattern = format->shebang();
			if(!pattern.empty() && regex::matches(pattern, firstLine)) return *format;
		}
		content.remove_prefix(firstLine.size());
	}
	const std::string_view start = text::trimmed(content.substr(0, SNIFFED_BYTES));
	for(const auto& format : all()) {
		if(format->isBegunBy(start)) return *format;
	}
	return unknown();
}
