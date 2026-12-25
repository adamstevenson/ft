#include "accessLogLine.h"

#include "numbers.h"
#include "regex.h"

#include <algorithm>

namespace {
	constexpr std::size_t STATUS_DIGITS = 3;
	const std::string DURATION = "~^(?:\\w+=)?(?|(\\d+(?:\\.\\d+)?)(ms|s)|(\\d+\\.\\d+)())$~";
	// The parts a line is written in, in order.
	enum part { WRITTEN_IP, WRITTEN_USER, WRITTEN_TIME, REQUEST, WRITTEN_STATUS, WRITTEN_BYTES,
		WRITTEN_REFERRER, WRITTEN_AGENT, FIRST_TOKEN, PART_COUNT };
	const Strings PART_NAMES = {"ip", "user", "time", "request", "status", "bytes", "referrer", "agent", "duration"};
	// A part the line does not have is a view of nothing.
	using lineParts = std::array<std::string_view, PART_COUNT>;

	bool isDigit(char character) {
		return character >= '0' && character <= '9';
	}

	bool isSpace(char character) {
		return character == ' ' || (character >= '\t' && character <= '\r');
	}

	// Takes a line apart from its front. Once something is not as asked for, nothing after it is read.
	class partReader {
	public:
		explicit partReader(std::string_view line) : left(line) {}

		bool isSound() const { return sound; }
		bool isAtGap() const { return left.empty() || isSpace(left.front()); }

		void skip(std::string_view expected) {
			sound = sound && left.starts_with(expected);
			if(sound) left.remove_prefix(expected.size());
		}

		void skipSpaces() {
			while(!left.empty() && isSpace(left.front())) left.remove_prefix(1);
		}

		std::string_view word() {
			return taken(std::find_if(left.begin(), left.end(), isSpace));
		}

		std::string_view digits() {
			return taken(std::find_if_not(left.begin(), left.end(), isDigit));
		}

		std::string_view digitsOrDash() {
			if(left.starts_with('-')) return taken(left.begin() + 1);
			return digits();
		}

		std::string_view upTo(char end) {
			return taken(left.begin() + static_cast<std::ptrdiff_t>(std::min(left.find(end), left.size())));
		}

		// What lies before the next quote that no backslash escapes; it may be empty.
		std::string_view quotedText() {
			std::size_t end = std::min(left.find('"'), left.size());
			// Few texts hold a backslash, and to find the first quote alone is several times as fast.
			if(text::contains(left.substr(0, end), "\\")) end = unescapedQuote();
			if(end >= left.size()) sound = false;
			const std::string_view found = left.substr(0, end);
			if(sound) left.remove_prefix(end);
			return found;
		}

	private:
		std::string_view left;
		bool sound = true;

		// Where the next quote is that no backslash escapes; past the end when there is none.
		std::size_t unescapedQuote() const {
			std::size_t at = 0;
			while(at < left.size() && left[at] != '"') {
				if(left[at] == '\\') at++;
				at++;
			}
			return at;
		}

		std::string_view taken(std::string_view::const_iterator end) {
			const std::string_view found = left.substr(0, static_cast<std::size_t>(end - left.begin()));
			if(found.empty()) sound = false;
			left.remove_prefix(found.size());
			return found;
		}
	};

	// ip, identity, user, [time], "request", status, bytes, then "referrer" "agent" and the first token after, both
	// optional. A regex takes several times as long, and a log has millions of lines. All it calls is inlined for the
	// same reason: the compiler stops inlining once the program has grown by 40 percent, whatever still waits for it.
	[[gnu::flatten]] std::optional<lineParts> partsOf(std::string_view line) {
		lineParts parts;
		partReader reader(line);
		parts[WRITTEN_IP] = reader.word();
		reader.skip(" ");
		reader.word();
		reader.skip(" ");
		parts[WRITTEN_USER] = reader.word();
		reader.skip(" [");
		parts[WRITTEN_TIME] = reader.upTo(']');
		reader.skip("] \"");
		parts[REQUEST] = reader.quotedText();
		reader.skip("\" ");
		parts[WRITTEN_STATUS] = reader.digits();
		reader.skip(" ");
		if(!reader.isSound() || parts[WRITTEN_STATUS].size() != STATUS_DIGITS) return std::nullopt;
		parts[WRITTEN_BYTES] = reader.digitsOrDash();
		partReader combined = reader;
		combined.skip(" \"");
		const std::string_view referrer = combined.quotedText();
		combined.skip("\" \"");
		const std::string_view agent = combined.quotedText();
		combined.skip("\"");
		if(combined.isSound() && combined.isAtGap()) {
			parts[WRITTEN_REFERRER] = referrer;
			parts[WRITTEN_AGENT] = agent;
			reader = combined;
		}
		if(!reader.isSound() || !reader.isAtGap()) return std::nullopt;
		reader.skipSpaces();
		const std::string_view token = reader.word();
		if(!token.empty()) parts[FIRST_TOKEN] = token;
		return parts;
	}

	// The digits less their leading zeros; a - stands for none sent.
	std::string_view wholeNumber(std::string_view written) {
		if(written == "-") return "0";
		return written.substr(std::min(written.find_first_not_of('0'), written.size() - 1));
	}

	// "GET /a?b=1 HTTP/1.1" as method, target, path, query and protocol. A request that is not two or three words (a -,
	// or bytes a scanner sent) is its target, with no method or protocol.
	void readRequest(std::string_view request, accessLogFields& fields) {
		std::string_view target = request;
		const auto spaces = std::count(request.begin(), request.end(), ' ');
		if(spaces == 1 || spaces == 2) {
			const std::size_t methodEnd = request.find(' ');
			fields.texts[accessLogFields::METHOD] = request.substr(0, methodEnd);
			target = request.substr(methodEnd + 1);
			const std::size_t targetEnd = target.find(' ');
			if(targetEnd != text::npos) fields.texts[accessLogFields::PROTOCOL] = target.substr(targetEnd + 1);
			target = target.substr(0, targetEnd);
		}
		const std::size_t mark = target.find('?');
		fields.texts[accessLogFields::TARGET] = target;
		fields.texts[accessLogFields::PATH] = target.substr(0, mark);
		if(mark != text::npos) fields.texts[accessLogFields::QUERY] = target.substr(mark + 1);
	}

	std::optional<double> millisecondsOf(std::string_view token) {
		std::vector<std::string_view> groups;
		if(token.empty() || !regex::find(DURATION, token, groups)) return std::nullopt;
		const double amount = text::toReal(groups[1]);
		if(groups[2] == "ms") return amount;
		return numbers::rounded(amount * 1000, 3);
	}

	std::optional<accessLogFields> parsed(std::string_view line) {
		const std::optional<lineParts> parts = partsOf(line);
		if(!parts) return std::nullopt;
		accessLogFields fields;
		fields.texts[accessLogFields::IP] = (*parts)[WRITTEN_IP];
		fields.texts[accessLogFields::USER] = (*parts)[WRITTEN_USER];
		fields.texts[accessLogFields::TIME] = (*parts)[WRITTEN_TIME];
		readRequest((*parts)[REQUEST], fields);
		fields.texts[accessLogFields::STATUS] = wholeNumber((*parts)[WRITTEN_STATUS]);
		fields.texts[accessLogFields::BYTES] = wholeNumber((*parts)[WRITTEN_BYTES]);
		fields.texts[accessLogFields::REFERRER] = (*parts)[WRITTEN_REFERRER];
		fields.texts[accessLogFields::AGENT] = (*parts)[WRITTEN_AGENT];
		fields.milliseconds = millisecondsOf((*parts)[FIRST_TOKEN]);
		return fields;
	}
}

std::string accessLogFields::text(place field) const {
	if(field == DURATION) return numbers::shown(milliseconds.value_or(0));
	return std::string(texts[field]);
}

double accessLogFields::number(place field) const {
	if(field == DURATION) return milliseconds.value_or(0);
	return text::toReal(texts[field]);
}

accessLogFields::place accessLogLine::placeOf(const std::string& field) {
	const auto found = std::find(FIELDS.begin(), FIELDS.end(), field);
	return static_cast<accessLogFields::place>(found - FIELDS.begin());
}

const accessLogFields* accessLogLine::fieldsOf(std::string_view line) {
	// A filter and a count read the same line one after the other. The fields point into this copy of it.
	thread_local std::string lastLine;
	thread_local std::optional<accessLogFields> lastFields;
	if(line != lastLine) {
		lastLine = line;
		lastFields = parsed(lastLine);
	}
	if(!lastFields) return nullptr;
	return &*lastFields;
}

std::vector<accessLogLine::span> accessLogLine::fieldSpans(std::string_view line) {
	std::vector<span> spans;
	const std::optional<lineParts> parts = partsOf(line);
	if(!parts) return spans;
	for(std::size_t number = 0; number < PART_COUNT; number++) {
		const std::string_view part = (*parts)[number];
		if(part.data() == nullptr) continue;
		const std::size_t start = static_cast<std::size_t>(part.data() - line.data());
		spans.push_back({PART_NAMES[number], start, start + part.size()});
	}
	return spans;
}

std::string accessLogLine::fieldAt(const std::vector<span>& spans, std::size_t offset) {
	for(const span& span : spans) {
		if(offset >= span.start && offset < span.end) return span.field;
	}
	return "";
}
