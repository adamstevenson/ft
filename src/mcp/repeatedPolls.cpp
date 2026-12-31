#include "callAdvisor.h"
#include "givenValue.h"
#include "httpClient.h"
#include "toolMentions.h"
#include "urlParts.h"
#include "wallClock.h"

namespace {
	// Two identical calls closer than this are a poll, not two separate questions.
	constexpr double POLL_SECONDS = 10;
	const Strings POLLED_TOOLS = {"ft_http", "ft_port", "ft_ps"};

	// Nothing when the call names no port or several.
	std::optional<long long> onePort(const Json& arguments) {
		Json ports = arguments["port"];
		if(!arguments["ports"].isNull()) ports = arguments["ports"];
		const Strings listed = givenValue::texts(ports);
		if(listed.size() != 1 || !text::isDigits(listed[0])) return std::nullopt;
		return text::toInteger(listed[0]);
	}

	// The url that ft_http asks: one that is no url by itself comes after base_url. '' for a call without one.
	std::string askedUrl(const Json& arguments) {
		std::string url = arguments["url"].text();
		if(url.empty()) return "";
		const std::string baseUrl = urlText::withScheme(arguments["base_url"].text());
		if(!urlText::isWeb(url) && !baseUrl.empty()) {
			url = text::trimRight(baseUrl, "/") + "/" + text::trimLeft(url, "/");
		}
		url = urlText::withScheme(url);
		if(!urlText::isWeb(url)) return "";
		return url;
	}

	// Whether the call is a request that changes something, so nothing may send it over and over.
	bool isWriting(const std::string& tool, const Json& arguments) {
		return tool == "ft_http" && text::isOneOf(text::upper(arguments["method"].text()), httpClient::WRITE_METHODS);
	}

	// Whether the request is more than its url, which is all that ft_wait sends.
	bool hasOwnHeaders(const Json& arguments) {
		return !givenValue::list(arguments["headers"]).empty() || !arguments["host"].text().empty();
	}

	// The ft_wait call for what the poll looks at, '' when no condition fits.
	std::string conditionCall(const std::string& tool, const Json& arguments) {
		const std::string url = askedUrl(arguments);
		if(tool == "ft_http" && !url.empty() && !hasOwnHeaders(arguments)) {
			return "ft_wait http=" + Json(url).plain() + " status=200 (or the status you expect)";
		}
		const std::optional<long long> polled = onePort(arguments);
		if(tool == "ft_port" && polled) {
			const std::string port = std::to_string(*polled);
			return "ft_wait port=" + port + " (listening) or port_free=" + port;
		}
		if(tool == "ft_ps" && arguments["pattern"].isText()) {
			const std::string pattern = arguments["pattern"].plain();
			return "ft_wait process=" + pattern + " (appears) or process_gone=" + pattern;
		}
		if(tool == "ft_ps" && !arguments["pid"].isNull()) {
			return "ft_wait pid=" + std::to_string(arguments["pid"].integer()) + " (exits)";
		}
		return "";
	}

	// That call, else the ft_retry call; '' when neither tool is served, or the call is not one to repeat.
	std::string waitCall(const std::string& tool, const Json& arguments) {
		if(isWriting(tool, arguments)) return "";
		const std::string call = toolMentions::advice(conditionCall(tool, arguments));
		if(!call.empty()) return call;
		return toolMentions::advice("ft_retry step={tool:\"" + mcpTool::stepName(tool)
			+ "\", ...} until_pattern=\"<what you expect>\"");
	}

	// The same HTTP check, port or process look made again within seconds is a poll: the model is waiting for a
	// server to come up or a process to end and pays a turn per look. The second such call ends with the one call that
	// waits for it. A poll is told once.
	class repeatedPolls : public callAdvisor {
	public:
		Strings notesFor(const std::string& tool, const Json& arguments) override {
			forgetOldCalls();
			const auto last = lastCalls.find(keyOf(tool, arguments));
			if(last == lastCalls.end() || last->second.isAdvised) return {};
			const std::string call = waitCall(tool, arguments);
			if(call.empty()) return {};
			return {text::format("the same %s call ran %.0fs ago; to wait for a change, ONE call checks until it holds: %s",
				tool.c_str(),
				wallClock::preciseNow() - last->second.at, call.c_str())};
		}

		void remember(const std::string& tool, const Json& arguments) override {
			if(!text::isOneOf(tool, POLLED_TOOLS)) return;
			const std::string key = keyOf(tool, arguments);
			const bool isPoll = lastCalls.contains(key);
			lastCalls[key] = {wallClock::preciseNow(), isPoll};
		}

	private:
		struct lastCall {
			double at = 0;
			// Whether it is a poll that has had its note.
			bool isAdvised = false;
		};

		std::unordered_map<std::string, lastCall> lastCalls;

		static std::string keyOf(const std::string& tool, Json arguments) {
			arguments.fields().sortByKey();
			return tool + " " + arguments.plain();
		}

		void forgetOldCalls() {
			const double oldest = wallClock::preciseNow() - POLL_SECONDS;
			std::erase_if(lastCalls, [&](const auto& call) { return call.second.at < oldest; });
		}
	};
}

callAdvisors::Made callAdvisors::repeatedPolls() {
	return std::make_unique<::repeatedPolls>();
}
