#pragma once
#include "fileFormat.h"

#include <memory>
#include <string>
#include <string_view>
#include <vector>

// Every format ft knows, and which of them a file has.
class fileFormats {
public:
	using list = std::vector<std::unique_ptr<fileFormat>>;

	// The file is read only when its name has no extension and says nothing. A file of no known format gets one that
	// reads the declarations most languages share.
	static const fileFormat& of(const std::string& path);
	// The same for content that need not be in the file yet.
	static const fileFormat& of(const std::string& path, std::string_view content);
	static const list& all();

private:
	static const fileFormat* named(const std::string& path);
	static const fileFormat& begunBy(std::string_view content);
};

// The formats by kind, each kind in a file of its own.
namespace formatKinds {
	void addScripts(fileFormats::list& formats);
	void addCompiled(fileFormats::list& formats);
	void addPages(fileFormats::list& formats);
	void addData(fileFormats::list& formats);
	void addServers(fileFormats::list& formats);
}
