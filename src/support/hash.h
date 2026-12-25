#pragma once
#include <memory>
#include <optional>
#include <string>
#include <string_view>

struct evp_md_ctx_st;

// Checksums by name (md5, sha1, sha256 ...) and random hex.
namespace hash {
	class digest {
	public:
		explicit digest(const std::string& algorithm);
		void add(std::string_view bytes);
		// Lower-case hex. The digest takes nothing more after this.
		std::string hex();

	private:
		struct release {
			void operator()(evp_md_ctx_st* used) const;
		};
		std::unique_ptr<evp_md_ctx_st, release> context;
	};

	std::string ofText(std::string_view text, const std::string& algorithm);
	// Nothing when the file cannot be read, with the reason in files::lastProblem().
	std::optional<std::string> ofFile(const std::string& path, const std::string& algorithm);
	std::string randomHex(std::size_t bytes);
	std::string hexOf(std::string_view bytes);
}
