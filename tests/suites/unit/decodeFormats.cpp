// ft decode: the format it takes a text for, tokens in words, and encoding.
#include "testCase.h"
#include "wallClock.h"

#include <openssl/evp.h>

namespace {
	std::string base64(const std::string& bytes) {
		// Four characters for each three bytes begun, and the NUL the library adds.
		std::string encoded((bytes.size() + 2) / 3 * 4 + 1, '\0');
		EVP_EncodeBlock(reinterpret_cast<unsigned char*>(encoded.data()),
			reinterpret_cast<const unsigned char*>(bytes.data()), static_cast<int>(bytes.size()));
		encoded.pop_back();
		return encoded;
	}

	std::string tokenPart(const std::string& bytes) {
		return text::trimRight(text::replace("/", "_", text::replace("+", "-", base64(bytes))), "=");
	}

	std::string webToken(const Json& claims) {
		return tokenPart(R"({"alg":"HS256","typ":"JWT"})") + "." + tokenPart(claims.plain()) + "."
			+ tokenPart(text::repeat("s", 32));
	}

	void checkDetected(testCase& test, const std::string& label, const std::string& given, const std::string& format,
		const std::string& decoded) {
		const programAnswer run = test.ft({"decode", given});
		test.check(label, text::startsWith(run.output, "decoded " + format) && run.says(decoded), run.all());
	}

	void detected(testCase& test) {
		const programAnswer run = test.ft({"decode", "aGVsbG8gd29ybGQ="});
		test.check("decode auto-detects base64 and says so", run.exit == 0
			&& text::startsWith(run.output, "decoded base64 (auto-detected)") && run.says("\nhello world"), run.all());
		checkDetected(test, "decode auto-detects url-safe base64", "aGk_Pz8", "base64url", "hi???");
		checkDetected(test, "decode auto-detects URL encoding", "a%20b%26c", "url", "\na b&c");
		checkDetected(test, "decode auto-detects hex", "68656c6c6f", "hex", "\nhello");
		checkDetected(test, "decode auto-detects quoted-printable", "caf=C3=A9 au lait", "qp", "caf\u00E9 au lait");
		checkDetected(test, "decode auto-detects JSON string escapes", R"("line\nnext \u00e9")", "json", "line\nnext \u00E9");
		const programAnswer json = test.ft({"decode", base64(R"({"a":1,"b":[2]})")});
		test.check("decode pretty-prints JSON it decodes", json.says("\"a\": 1"), json.all());
		const programAnswer binary = test.ft({"decode", "--as", "base64", base64(std::string("\x00\xFF\x10" "binary", 9))});
		test.check("decode shows binary output as hex and says it is binary",
			binary.says("binary") && binary.says("00 ff 10"), binary.all());
		const programAnswer unplaced = test.ft({"decode", "just some words here!"});
		test.check("decode of text it cannot place exits 2 and names the formats",
			unplaced.exit == 2 && unplaced.says("base64"), unplaced.all());
	}

	void webTokens(testCase& test) {
		const long long now = wallClock::now();
		const programAnswer valid = test.ft({"decode",
			webToken(Json::object({{"sub", "42"}, {"exp", now + 7230}, {"iat", now - 3630}}))});
		test.check("decode reads a JWT: header, claims, times in words, signature not verified",
			text::startsWith(valid.output, "decoded jwt (auto-detected)") && valid.says("\"sub\": \"42\"")
			&& valid.says("\"alg\": \"HS256\"") && valid.says("expires in 2h") && valid.says("issued 1h")
			&& valid.says("NOT verified"), valid.all());
		const programAnswer expired = test.ft({"decode", webToken(Json::object({{"exp", now - 3 * 86400 - 30}}))});
		test.check("decode says how long ago a JWT expired", expired.says("expired 3d"), expired.all());
	}

	void encoded(testCase& test) {
		const programAnswer base = test.ft({"decode", "--encode", "--as", "base64", "hello world"});
		test.check("decode --encode makes base64", base.exit == 0 && base.says("\naGVsbG8gd29ybGQ="), base.all());
		const programAnswer url = test.ft({"decode", "--encode", "--as", "url", "a b&c"});
		test.check("decode --encode makes URL encoding", url.says("\na%20b%26c"), url.all());
		const programAnswer hex = test.ft({"decode", "--encode", "--as", "hex", "hi"});
		test.check("decode --encode makes hex", hex.says("\n6869"), hex.all());
		const programAnswer unnamed = test.ft({"decode", "--encode", "hi"});
		test.check("decode --encode needs as", unnamed.exit == 1 && unnamed.complains("as"), unnamed.errors);
	}

	void filesAndRecords(testCase& test) {
		test.write("b64.txt", "aGVsbG8gd29ybGQ=\n");
		const programAnswer file = test.ft({"decode", "--file", "b64.txt"});
		test.check("decode reads a file", file.exit == 0 && file.says("\nhello world"), file.all());
		const programAnswer recorded = test.ft({"--records", "decode", "aGVsbG8gd29ybGQ="});
		test.same("decode --records hands on the decoded text alone", recorded.json()["data"], "hello world\n");
	}

	const testGroup GROUP("unit", {{"decode detects a format", detected}, {"decode of web tokens", webTokens},
		{"decode --encode", encoded}, {"decode of a file, and its records", filesAndRecords}});
}
