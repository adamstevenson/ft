#include "argParser.h"
#include "atomicFile.h"
#include "commands.h"
#include "compression.h"
#include "encodedText.h"
#include "encodingFacts.h"
#include "exactNumbers.h"
#include "fail.h"
#include "files.h"
#include "ftReport.h"
#include "hash.h"
#include "jwtReport.h"
#include "linkChain.h"
#include "newFileMode.h"
#include "pathKind.h"
#include "pemReport.h"
#include "regex.h"
#include "replacementFile.h"
#include "shownPath.h"
#include "toolMentions.h"
#include "wording.h"

#include <algorithm>
#include <cerrno>

namespace {
	constexpr std::size_t SHOWN_BYTES = 4000;
	constexpr std::size_t HEX_PREVIEW = 256;
	constexpr long long FILE_LIMIT = 16777216;
	// Every further encoding can double the text or more, so a list of them could fill the memory.
	constexpr std::size_t MOST_ENCODED_BYTES = 268435456;
	constexpr mode_t NEW_FILE_MODE = 0666;
	constexpr const char* USAGE =
		"usage: ft decode [--as <format>] [--encode] [--to <file>] [--force] [--file <file>] [text]";
	constexpr const char* AUTO_DETECTED = "auto-detected";
	const std::string CHARSET = "~^(latin|iso[-_ ]?8859|windows|cp\\d|utf|ascii$|mac|koi8)~i";
	// An Authorization header with its token, or the header's value alone.
	const std::string AUTHORIZATION = "~^(?:Authorization:\\s*)?(?:Bearer|Basic)\\s+(\\S+)$~i";
	// Control characters that no text holds: all but tab, line breaks, form feed and the escape that colors begin with.
	const std::string BINARY_CONTROL = "~[\\x00-\\x08\\x0B\\x0E-\\x1A\\x1C-\\x1F\\x7F]~";
	// Formats that are described instead of turned into bytes.
	const Strings DESCRIBED = {"jwt", "pem"};

	// What to do about a charset, which no format here undoes.
	std::string charsetWords() {
		return std::string("; ") + encodingFacts::READ_AS_IT_IS
			+ toolMentions::advice("; ft_encoding to_utf8=true rewrites it on disk");
	}

	std::string formatNames() {
		return text::join(", ", encodedText::formats()) + ", " + text::join(", ", DESCRIBED);
	}

	// The formats of as, in the order they are undone or applied.
	Strings stepsOf(const std::string& as) {
		Strings known = encodedText::formats();
		known.insert(known.end(), DESCRIBED.begin(), DESCRIBED.end());
		Strings steps = regex::split("~[,\\s]+~", as, -1, false);
		for(const std::string& step : steps) {
			if(text::isOneOf(step, known)) continue;
			const std::string taken = "as takes " + formatNames();
			if(regex::matches(CHARSET, step)) fail(taken + "; '" + step + "' is a charset" + charsetWords());
			fail(taken + ", not '" + step + "'");
		}
		return steps;
	}

	// Renaming over a link would replace the link itself and orphan its target.
	std::string withoutLink(const std::string& path) {
		const std::string target = linkChain::followed(path);
		if(!target.empty()) return target;
		const linkChain chain = linkChain::of(path);
		if(!chain.resolves()) fail(shownPath::of(path) + " " + chain.deadEndText() + "; nothing was written");
		// Such as /dev/stdout on a pipe.
		fail(shownPath::of(path) + " is a symlink to something without a path, which no file can replace; nothing was "
			"written");
	}

	// Where the result goes.
	class resultOutput {
	public:
		// target '' shows it.
		resultOutput(std::string target, bool isForced) : target(std::move(target)), isForced(isForced) {
			if(!isFile()) return;
			place = withoutLink(this->target);
			if(!isForced && files::exists(place)) refuseStanding();
		}

		bool isFile() const { return !target.empty(); }

		// opening is what was done, "decoded hex (as asked)".
		int give(const std::string& bytes, const std::string& opening) const {
			if(isFile()) return write(bytes, opening);
			if(!encodedText::isText(bytes)) return showBinary(bytes, opening);
			return showText(bytes, opening);
		}

	private:
		// As given, which messages name.
		std::string target;
		// Where a link given as the target leads, else the target.
		std::string place;
		bool isForced;

		[[noreturn]] void refuseStanding() const {
			fail(shownPath::of(target) + " already exists; pass force to replace it");
		}

		// Decoding takes its time, and a file made meanwhile must not be lost.
		void create(const std::string& bytes) const {
			const std::string shown = shownPath::of(target);
			replacementFile file(place, standingFile::refused);
			if(file.path().empty()) fail("cannot create a temp file next to " + shown + ": " + files::lastProblem());
			if(!file.append(bytes)) fail("cannot write: " + shown + ": " + files::lastProblem());
			if(file.install(newFileMode::allowed(NEW_FILE_MODE))) return;
			if(errno == EEXIST) refuseStanding();
			fail("cannot create: " + shown + ": " + files::lastProblem());
		}

		// Answers the note there is on the owner of the new file.
		std::string replace(const std::string& bytes) const {
			mode_t mode = newFileMode::allowed(NEW_FILE_MODE);
			const std::optional<struct stat> there = files::status(place);
			if(there && pathKind::isFile(*there)) mode = pathKind::modeOf(*there);
			return atomicFile::write({place, target}, bytes, mode);
		}

		int write(const std::string& bytes, const std::string& opening) const {
			std::string note;
			if(isForced) {
				note = replace(bytes);
			} else {
				create(bytes);
			}
			ftReport::verdict(opening + ": " + quantity::of(bytes.size(), "byte", "bytes")
				+ " written to " + shownPath::of(target) + ftReport::DONE);
			ftReport::file(target);
			if(!note.empty()) ftReport::note(note);
			return FT_OK;
		}

		static int showBinary(const std::string& bytes, const std::string& opening) {
			const std::size_t shown = std::min(bytes.size(), HEX_PREVIEW);
			Strings preview;
			for(const char byte : bytes.substr(0, shown)) preview.push_back(hash::hexOf(std::string_view(&byte, 1)));
			ftReport::verdict(opening + ": " + std::to_string(bytes.size()) + " bytes, binary; the first "
				+ std::to_string(shown) + " as hex");
			ftReport::row(text::join(" ", preview) + "\n", hash::hexOf(bytes) + "\n");
			ftReport::note("to=\"<file>\" writes the bytes themselves");
			return FT_OK;
		}

		static int showText(const std::string& bytes, const std::string& opening) {
			const std::string text = text::trimRight(exactNumbers::pretty(bytes), "\n");
			ftReport::verdict(opening + ": " + quantity::of(bytes.size(), "byte", "bytes") + " of UTF-8 text");
			if(text.size() <= SHOWN_BYTES) {
				ftReport::row(text + "\n", text + "\n");
				return FT_OK;
			}
			ftReport::row(text.substr(0, utf8Text::charStart(text, SHOWN_BYTES)) + "\n", text + "\n");
			ftReport::note("clipped at " + std::to_string(SHOWN_BYTES)
				+ " bytes; the whole text goes " + toolMentions::advice("on through ft_pipe, or ") + "into a file with to");
			return FT_OK;
		}
	};

	std::string encodedBy(const Strings& steps, const std::string& bytes) {
		std::string encoded = bytes;
		for(const std::string& step : steps) {
			encoded = encodedText::encode(encoded, step);
			if(encoded.size() <= MOST_ENCODED_BYTES) continue;
			fail("the text grows to over 256MB when encoded as " + text::join(", then ", steps) + "; name fewer formats in as");
		}
		return encoded;
	}

	int encode(const std::string& bytes, const Strings& steps, const resultOutput& output) {
		const Strings encodings = encodedText::encodings();
		const bool canEncode = std::all_of(steps.begin(), steps.end(), [&encodings](const std::string& step) {
			return text::isOneOf(step, encodings);
		});
		if(steps.empty() || !canEncode) fail("encode needs as: " + text::join(", ", encodings));
		const std::string encoded = encodedBy(steps, bytes);
		const std::string opening = "encoded as " + text::join(", then ", steps);
		if(output.isFile() || !encodedText::isText(encoded)) return output.give(encoded, opening);
		ftReport::verdict(opening + ": " + quantity::of(bytes.size(), "byte", "bytes") + " to "
			+ quantity::of(encoded.size(), "character", "characters"));
		ftReport::row(encoded + "\n", encoded + "\n");
		return FT_OK;
	}

	std::string withoutHeader(const std::string& text) {
		return regex::replace(AUTHORIZATION, "$1", text::trim(text));
	}

	int describe(const std::string& text, const std::string& format, const std::string& how, const resultOutput& output) {
		if(output.isFile()) fail(format + " is described, not turned into bytes, so there is nothing for to to write");
		if(format == "jwt") return jwtReport::show(withoutHeader(text), how);
		return pemReport::show(text, how);
	}

	int decodeAsAsked(std::string text, Strings steps, const resultOutput& output) {
		const std::string last = steps.back();
		const std::string words = text::join(", then ", steps);
		const bool isDescribed = text::isOneOf(last, DESCRIBED);
		if(isDescribed) steps.pop_back();
		for(const std::string& step : steps) {
			if(text::isOneOf(step, DESCRIBED)) {
				fail(step + " is described, not turned into bytes, so it can only be the last format");
			}
			text = encodedText::decode(text, step);
		}
		if(isDescribed) return describe(text, last, "as asked", output);
		return output.give(text, "decoded " + words + " (as asked)");
	}

	// What was compressed before it was written as text is decompressed as well.
	int decodeAsDetected(const std::string& input, const resultOutput& output) {
		const std::string text = withoutHeader(input);
		if(jwtReport::isIn(text)) return describe(text, "jwt", AUTO_DETECTED, output);
		if(pemReport::isIn(text)) return describe(text, "pem", AUTO_DETECTED, output);
		std::string format = encodedText::detect(input);
		std::string bytes = input;
		if(format.empty()) {
			format = encodedText::detect(text);
			bytes = text;
		}
		if(format.empty() && encodingFacts::ofBytes(input).isGuess()) {
			if(regex::matches(BINARY_CONTROL, input)) {
				return ftReport::noResult("this looks like binary data in no format ft can tell; pass as: " + formatNames());
			}
			return ftReport::noResult("this is plain text in a charset other than UTF-8, not " + formatNames() + charsetWords());
		}
		if(format.empty()) return ftReport::noResult("could not tell how this text is encoded; pass as: " + formatNames());
		std::string words = format;
		bytes = encodedText::decode(bytes, format);
		const std::string packing = compression::formatIn(bytes);
		std::string note;
		if(!packing.empty()) {
			std::string unpacked;
			// The first bytes alone may be an accident.
			if(failureOf([&]() { unpacked = encodedText::decode(bytes, packing); })) {
				note = "the bytes begin like " + packing + " but do not unpack as it, so they are given as they are";
			} else {
				bytes = std::move(unpacked);
				words += ", then " + packing;
			}
		}
		const int exit = output.give(bytes, "decoded " + words + " (" + AUTO_DETECTED + ")");
		ftReport::note(note);
		return exit;
	}

	std::string inputOf(const Strings& positional, const std::string& file) {
		if(!file.empty() && !positional.empty()) fail("give text or file, not both");
		if(positional.size() > 1 || (file.empty() && positional.empty())) fail(USAGE);
		if(file.empty()) return positional[0];
		const std::string shown = shownPath::of(file);
		if(!files::isFile(file)) fail("no such file: " + shown);
		if(files::size(file) > FILE_LIMIT) fail(shown + " is over 16MB");
		const std::optional<std::string> content = files::read(file);
		if(!content) fail("cannot read " + shown + ": " + files::lastProblem());
		return *content;
	}

	class decodeCommand : public ftCommand {
	public:
		std::string name() const override;
		std::string summary() const override;
		std::string helpText() const override;
		Json spec() const override;
		int run(const Strings& arguments) override;
	};
}

commands::Made commands::decode() {
	return std::make_unique<decodeCommand>();
}

std::string decodeCommand::name() const {
	return "decode";
}

std::string decodeCommand::summary() const {
	return "decode or encode base64, URL, hex, escapes, JWTs, certificates, compressed data and more";
}

std::string decodeCommand::helpText() const {
	return std::string(USAGE) + "\n\n"
		"Decodes the text, or the file's content. Without --as it picks the format and says which.\n"
		"Decoded JSON is pretty-printed; binary output is shown as hex, and --to writes it to a file.\n\n"
		"  base64 (either alphabet), base64url, base32, base58, ascii85, base85\n"
		"  hex (0x48, \\x48, 48:65 and the dumps of xxd and hexdump -C too), binary, decimal\n"
		"  url, form (a query string, as JSON), html (entities), punycode (xn--), data (a data: URI)\n"
		"  json (string escapes), escapes (of C, JavaScript, Python, PHP and U+0048), rot13\n"
		"  qp (quoted-printable), mime (=?UTF-8?B?...?= of a mail header), uuencode\n"
		"  php (serialize()), msgpack, cbor: read as JSON\n"
		"  gzip, xz, bzip2, zstd, lz4, brotli, lzma, lzip, zlib, deflate: their bytes, or those in base64\n"
		"  jwt: its header, its claims and exp, nbf and iat as dates and in words; the signature is\n"
		"    never verified\n"
		"  pem: whose certificate, its dates and names, the kind and size of a key; never a private key\n\n"
		"--as takes several in order too: --as url,base64,deflate undoes the three from the outside in.\n"
		"--encode with --as goes the other way, --as gzip,base64 compressing first; php, msgpack,\n"
		"cbor, lzip, jwt and pem are only read.\n\n"
		+ argParser::optionsHelp(spec());
}

Json decodeCommand::spec() const {
	return Json::object({
		{"tool", "decode"},
		{"input", "file"},
		{"data", "decoded text"},
		{"examples", Json::list({Json::object({{"args", Json::list({"aGVsbG8gd29ybGQ="})}, {"expect", "result"}})})},
		{"description", "Decode text or a file (base64 -d, xxd -r, openssl x509, jwt.io); detects the format unless as is "
			"given. encode=true goes the other way."},
		{"records", true},
		{"okExits", Json::list({FT_OK, FT_NO_MATCH})},
		{"requiredOneOf", Json::list({"text", "file"})},
		{"params", Json::object({
			{"text", Json::object({{"type", "string"}, {"cli", "positional"}, {"terse", true}, {"description", "The text"}})},
			{"file", Json::object({{"type", "string"}, {"cli", "--file"}, {"path", true}, {"terse", true},
				{"description", "A file to read it from"}})},
			{"as", Json::object({{"type", "string"}, {"cli", "--as"}, {"placeholder", "format"},
				{"description", "base64, base32, hex, url, form, html, json, escapes, data, qp, mime, php, msgpack, cbor, jwt, "
					"pem, gzip, xz...; several in order: \"gzip,base64\""}})},
			{"encode", Json::object({{"type", "boolean"}, {"cli", "--encode"}, {"terse", true},
				{"description", "Encode instead"}})},
			{"to", Json::object({{"type", "string"}, {"cli", "--to"}, {"placeholder", "file"}, {"path", true},
				{"description", "Output file"}})},
			{"force", Json::object({{"type", "boolean"}, {"cli", "--force"}, {"terse", true},
				{"description", "Replace the file that --to names"}})},
		})},
	});
}

int decodeCommand::run(const Strings& arguments) {
	const parsedArguments parsed = argParser::parseSpec(spec(), arguments);
	const std::string input = inputOf(parsed.positional, parsed.flags.text("--file"));
	const Strings steps = stepsOf(parsed.flags.text("--as"));
	const resultOutput output(parsed.flags.text("--to"), parsed.flags.has("--force"));
	if(parsed.flags.has("--encode")) return encode(input, steps, output);
	if(steps.empty()) return decodeAsDetected(input, output);
	return decodeAsAsked(input, steps, output);
}
