// ft decode over every format it knows. The encoded texts were written by Python, PHP or the format's own standard.
#include "encodedText.h"
#include "mcpClient.h"
#include "regex.h"
#include "testCase.h"
#include "testCertificates.h"
#include "text.h"

namespace {
	const std::string PLAIN = "Zo\u00eb & <b>\"you\"</b>\n";

	std::string everyByte() {
		std::string bytes;
		for(int byte = 0; byte < 256; byte++) bytes += static_cast<char>(byte);
		return bytes;
	}

	struct sample {
		std::string format;
		std::string written;
		std::string plain;
	};

	const std::vector<sample> SAMPLES = {
		{"base32", "LJX4HKZAEYQDYYR6EJ4W65JCHQXWEPQK", PLAIN},
		{"ascii85", "<~>&V<Z+=83n@Qku]Dfm6d04I*P~>", PLAIN},
		{"ascii85", "<~z@:B~>", std::string("\0\0\0\0ab", 6)},
		{"base85", "T5rRvASNI@Vm=~yZ*?L(FJe9l", PLAIN},
		{"base58", "5L9GKndxjFYsHbGcjq7wTBJCK", "hello base58 world"},
		{"base58", "119p", std::string("\0\0\x01\xff", 4)},
		{"binary", "01101000 01101001", "hi"},
		{"decimal", "104 101 108 108 111", "hello"},
		{"html", "&lt;a href=&quot;x&quot;&gt; &amp; &#39;", "<a href=\"x\"> & '"},
		{"punycode", "xn--bcher-kva.example", "b\u00fccher.example"},
		{"punycode", "xn--r8jz45g.xn--zckzah", "\u4f8b\u3048.\u30c6\u30b9\u30c8"},
		{"punycode", "http://xn--80aafi6cg/a", "http://\u043f\u0440\u0430\u0432\u0434\u0430/a"},
		{"json", "\"line\\n\\\"q\\\"\"", "line\n\"q\""},
		{"escapes", "caf\\u00e9 \\ud83d\\ude00\\t\\x00\\\\", std::string("caf\u00e9 \U0001f600\t\0\\", 13)},
		{"rot13", "Uryyb", "Hello"},
		{"qp", "Zo=C3=AB & <b>\"you\"</b>\n", PLAIN},
		{"data", "data:text/plain;charset=utf-8;base64,aGkgKyBtb3JlPw==", "hi + more?"},
		{"form", "a=1%20%26&b=x&b=y&c=", "{\"a\":\"1 &\",\"b\":[\"x\",\"y\"],\"c\":\"\"}"},
		{"uuencode", "begin 644 data\nL5&AE('%U:6-K(&)R;W=N(&9O>\"!J=6UP<R!O=F5R('1H92!L87IY(&1O9RX`\n`\nend",
			"The quick brown fox jumps over the lazy dog."},
	};

	void knownTexts(testCase& test) {
		for(const auto& [format, written, plain] : SAMPLES) {
			const std::string label = format + " " + written.substr(0, 20);
			test.same("read " + label, encodedText::decode(written, format), plain);
			test.same("write " + label, encodedText::encode(plain, format), written);
		}
	}

	void everythingComesBack(testCase& test) {
		const Strings onlyText = {"json", "mime", "html"};
		const std::string text = "Zo\u00eb, \u4f8b\u3048 \U0001f600 = \"quoted\" 'x' \\ & <tag>; "
			+ text::repeat("long line ", 30) + "\nend.";
		for(const std::string& format : encodedText::encodings()) {
			if(format == "form" || format == "punycode") continue;
			test.same("text through " + format, encodedText::decode(encodedText::encode(text, format), format), text);
			if(text::isOneOf(format, onlyText)) continue;
			for(const std::size_t length : {1, 2, 3, 4, 5, 256}) {
				const std::string bytes = text::part(everyByte(), 256 - static_cast<long long>(length));
				test.same(std::to_string(length) + " bytes through " + format,
					encodedText::decode(encodedText::encode(bytes, format), format), bytes);
			}
		}
	}

	void formatsAreTold(testCase& test) {
		const std::vector<std::pair<std::string, std::string>> texts = {
			{"base32", "LJX4HKZAEYQDYYR6EJ4W65JCHQXWEPQK"}, {"ascii85", "<~>&V<Z+=83n@Qku]Dfm6d04I*P~>"},
			{"base58", "5L9GKndxjFYsHbGcjq7wTBJCK"}, {"binary", "01101000 01101001"}, {"decimal", "[104, 101, 108, 108, 111]"},
			{"html", "a &lt; b"}, {"punycode", "xn--bcher-kva.example"}, {"escapes", "\\x68\\u{1F600}"},
			{"escapes", "\"caf\\303\\251.txt\""}, {"escapes", "U+0048 U+0069"}, {"data", "data:,a%20b"},
			{"form", "?q=a+b&page=2"}, {"mime", "Subject: =?utf-8?Q?caf=C3=A9_?= =?iso-8859-1?Q?=E9?="},
			{"php", "a:1:{i:0;s:2:\"hi\";}"}, {"hex", "0x68, 0x69"}, {"hex", "\\x68\\x69"}, {"hex", "68:65:6c:6c"},
			{"base64", "aGVsbG8gd29ybGQ="}, {"url", "a%20b"}, {"json", "\"a\\nb\""}, {"qp", "caf=C3=A9"},
			{"qp", "<a href=3D\"x\">"}, {"qp", "Hello,=20\nyou"}, {"qp", text::repeat("word ", 14) + "=\nend"},
			{"escapes", "U+00E9"},
		};
		for(const auto& [format, text] : texts) test.same(text + " is " + format, encodedText::detect(text), format);
		for(const char* text : {"just some words here!", "2026-12-24", "C:\\new\\101.txt", "a = b", "10, 20",
			"https://ft.test/?a=1&b=2", "550e8400-e29b-41d4-a716-446655440000", "AT&T; more", "password", "INTERNATIONAL",
			"say \"no\\tthing\" here", "https://x.test/?a=20", "timeout=30 seconds", "SELECT * FROM t WHERE id=42",
			"A=\nB=20", "https://x.test/?view=3D", "WHERE id=20", "a=E9", "the character U+00E9 is an e"}) {
			test.same(std::string(text) + " is no format", encodedText::detect(text), "");
		}
	}

	void readTexts(testCase& test) {
		const auto reads = [&test](const std::string& label, const Strings& arguments, const std::string& words) {
			Strings command = {"decode"};
			command.insert(command.end(), arguments.begin(), arguments.end());
			test.answers(label, test.ft(command), 0, words);
		};
		reads("an escaped path of git", {"\"caf\\303\\251.txt\""}, "\ncaf\u00e9.txt");
		reads("mime words, the blank between them dropped", {"Subject: =?utf-8?Q?caf=C3=A9_?= =?iso-8859-1?Q?=E9?="},
			"Subject: caf\u00e9 \u00e9");
		reads("a dump of xxd", {"00000000: 6865 6c6c 6f20 776f 726c 642c 2074 6869  hello world, thi\n"
			"00000010: 7320 6973                                s is"}, "\nhello world, this is");
		reads("a dump of hexdump -C", {"00000000  68 65 6c 6c 6f 20 77 6f  72 6c 64 2c 20 74 68 69  |hello world, thi|\n"
			"00000010  73 20 69 73                                       |s is|\n00000014"}, "\nhello world, this is");
		reads("numbers of one hex digit", {"0x9, 0x41"}, "\n\tA");
		reads("a query string as JSON", {"q=a+b&page=2"}, "\"q\": \"a b\",\n    \"page\": \"2\"");
		reads("a token behind Bearer", {"Authorization: Bearer eyJhbGciOiJIUzI1NiJ9.eyJzdWIiOiI0MiJ9.c2ln"},
			"\"sub\": \"42\"");
		reads("a password behind Basic", {"Basic dXNlcjpwYXNz"}, "\nuser:pass");
		test.answers("a charset is no format", test.ft({"decode", "--as", "latin1", "x"}), 1, "is a charset");
		test.answers("ascii85 is not taken for ASCII", test.ft({"decode", "--as", "ascii85", "<~z~>"}), 0, "4 bytes, binary");
		test.answers("an unknown one names the known", test.ft({"decode", "--as", "base99", "x"}), 1,
			"base64, base64url, base32");
		test.answers("what is only read is not written", test.ft({"decode", "--encode", "--as", "cbor", "x"}), 1,
			"encode needs as");
		test.answers("form takes an object", test.ft({"decode", "--encode", "--as", "form", "x"}), 1, "takes a JSON object");
	}

	void damagedTokens(testCase& test) {
		const std::string header = "eyJhbGciOiJIUzI1NiJ9";
		test.answers("what is no token", test.ft({"decode", "--as", "jwt", "not a token at all"}), 1,
			"this is not valid jwt: its header does not decode");
		const programAnswer cut = test.ft({"decode", header + ".eyJzdWIiOiIxMjM0NTY3.abc"});
		test.answers("claims cut short", cut, 1, "decoded jwt (auto-detected), less its claims, which are cut");
		test.check("are not shown as none", cut.says("\"alg\": \"HS256\"") && !cut.says("claims: []"), cut.all());
		test.answers("a token behind Bearer that is said to be one",
			test.ft({"decode", "--as", "jwt", "Bearer " + header + ".eyJzdWIiOiIxIn0.abc"}), 0, "(HS256), not verified");
	}

	void hexDumps(testCase& test) {
		const auto isRead = [&test](const std::string& label, const std::string& dump, const std::string& bytes) {
			test.same(label + ", told", encodedText::detect(dump), "hex");
			test.same(label, encodedText::decode(dump, "hex"), bytes);
		};
		isRead("a dump with 0x in its text", "00000000  72 65 67 20 30 78 34 38  20 6f 6b  |reg 0x48 ok|", "reg 0x48 ok");
		const std::string zeros = "00 00 00 00 00 00 00 00  00 00 00 00 00 00 00 00";
		isRead("rows that repeat", "00000100  " + zeros + "  |................|\n*\n00000140  68 69  |hi|\n00000142",
			std::string(64, '\0') + "hi");
		isRead("rows that repeat up to the end", "00000000  " + zeros + "  |................|\n*\n00000030\n",
			std::string(48, '\0'));
		isRead("rows of xxd that repeat", "00000000: 6161 6161 6161 6161 6161 6161 6161 6161  aaaaaaaaaaaaaaaa\n*\n"
			"00000030: 6162  ab", std::string(48, 'a') + "ab");
		test.same("one long number", encodedText::decode("0x48656c6c6f", "hex"), "Hello");
		for(const std::string& broken : Strings{"0x123, 0x456", "0x4865 0x6c6c", "00000000  " + zeros + "  |................|\n*\n",
			"00000000  " + zeros + "  |................|\n*\n00000031",
			"00000000  " + zeros + "  |................|\n*\nffffffffffffffff"}) {
			test.answers("no bytes for sure in " + broken, test.ft({"decode", "--as", "hex", broken}), 1, "this is not valid hex");
		}
		// Each stretch may be as long as this, the two together not.
		const std::string stretch = "  " + zeros + "  |................|\n*\n";
		test.answers("a few rows that stand for more than the most bytes",
			test.ft({"decode", "--as", "hex", "00000000" + stretch + "01000000" + stretch + "02000000"}), 1,
			"this is not valid hex");
	}

	void wordsOfAMailHeader(testCase& test) {
		const auto isRead = [&test](const std::string& header, const std::string& plain) {
			test.same("read " + header, encodedText::decode(header, "mime"), plain);
		};
		isRead("=?UTF-8?B?w6nD?= =?utf-8?Q?=A9_x?= y", "\u00e9\u00e9 x y");
		isRead("a =?utf-8?Q?=C3?= b =?utf-8?Q?=A9?=", "a ? b ?");
		isRead("=?utf-8?Q?=C3=A9?= =?iso-8859-1?Q?=E9?= =?nosuch?Q?=E9?=", "\u00e9\u00e9=?nosuch?Q?=E9?=");
		isRead("=?utf-8?Q?a?= =?utf-8?B?!?= =?utf-8?Q?b?=", "a=?utf-8?B?!?=b");
		const std::string empty = std::string("=?utf-8?Q?") + "?=";
		isRead(empty, empty);
	}

	void textsInQuotes(testCase& test) {
		test.same("two texts in quotes keep them", encodedText::decode(R"("a\n" and "b")", "escapes"), "\"a\n\" and \"b\"");
		test.same("one loses them", encodedText::decode(R"("a\"\n")", "escapes"), "a\"\n");
		test.same("and so does one in the other kind", encodedText::decode(R"('it\x41 "b"')", "escapes"), "itA \"b\"");
	}

	void namesToEncode(testCase& test) {
		test.same("names have small letters", encodedText::encode("B\u00fcCHER.DE http://b\u00fccher.de/A", "punycode"),
			"xn--bcher-kva.DE http://xn--bcher-kva.de/A");
		for(const std::string& text : Strings{"\u00dcBER.de", text::repeat("a", 60) + "\u00fc.de"}) {
			test.answers("no name: " + text, test.ft({"decode", "--encode", "--as", "punycode", text}), 1,
				"punycode cannot hold this: it takes UTF-8 text with no capitals outside ASCII");
		}
		test.write("long.txt", text::repeat("a", 1600000) + " \u00fc.de");
		test.answers("a name behind a long text", test.ft({"decode", "--encode", "--as", "punycode", "--to", "out.txt", "--file",
			"long.txt"}), 0, "done");
		test.check("is encoded too", text::endsWith(test.read("out.txt"), "a xn--tda.de"));
	}

	void invalidTexts(testCase& test) {
		for(const char* format : {"base64", "hex", "base32", "base58", "base85", "ascii85", "binary", "decimal", "data",
			"mime", "uuencode", "punycode", "php", "msgpack", "cbor", "gzip", "xz", "brotli", "pem"}) {
			test.answers(std::string("no valid ") + format, test.ft({"decode", "--as", format, "!0 \u00e9 v"}), 1,
				std::string("this is not valid ") + format);
		}
		test.answers("half a pair of UTF-16 is the number of no character",
			test.ft({"decode", "--as", "decimal", "55296 300 65 66"}), 1, "this is not valid decimal");
	}

	void compressedData(testCase& test) {
		test.answers("gzip in base64 is undone in one go",
			test.ft({"decode", "H4sIAAAAAAAC/6tWSlSyijbUMYqtBQCE29YXCwAAAA=="}), 0,
			"decoded base64, then gzip (auto-detected): 11 bytes");
		test.answers("zlib in base64", test.ft({"decode", "--as", "zlib", "eJzLSM3JyVeoyslMAgAVlQPm"}), 0, "\nhello zlib");
		test.answers("several formats in order", test.ft({"decode", "--as", "url,base64,deflate",
			"sylOzM0psHIsLcnIC0otLE0tLtG3AwA%3D"}), 0, "\n<samlp:AuthnRequest/>");
		test.answers("and written in order", test.ft({"decode", "--encode", "--as", "zlib,base64", "hello zlib"}), 0,
			"encoded as zlib, then base64: 10 bytes");
		test.write("a.txt", text::repeat("a line of text\n", 100));
		for(const char* format : {"gzip", "xz", "bzip2", "zstd", "lz4", "brotli", "lzma", "zlib", "deflate"}) {
			const std::string packed = std::string("a.") + format;
			test.answers(std::string("write ") + format + " to a file",
				test.ft({"decode", "--encode", "--as", format, "--to", packed, "--file", "a.txt"}), 0,
				"written to " + packed + "; done");
			test.answers("and read it back", test.ft({"decode", "--as", format, "--file", packed, "--to", packed + ".txt"}), 0,
				"1500 bytes");
			test.same("the same bytes", test.read(packed + ".txt"), test.read("a.txt"));
		}
		test.answers("a compressed file is told", test.ft({"decode", "--file", "a.xz"}), 0, "decoded xz (auto-detected)");
	}

	void phpTexts(testCase& test) {
		const std::string object = "a:3:{i:0;O:1:\"P\":3:{s:1:\"a\";i:1;s:4:\"" + std::string("\0*\0b", 4)
			+ "\";a:3:{i:0;d:1.5;i:1;b:1;i:2;N;}s:4:\"" + std::string("\0P\0c", 4)
			+ "\";s:6:\"\u00e9\"q\u00e9\";}s:1:\"k\";d:INF;s:1:\"n\";a:0:{}}";
		test.same("an object, its private names plain", encodedText::decode(object, "php"),
			"{\"0\":{\"__class\":\"P\",\"a\":1,\"b\":[1.5,true,null],\"c\":\"\u00e9\\\"q\u00e9\"},\"k\":\"Infinity\",\"n\":[]}");
		test.same("a number below zero", encodedText::decode("i:-5;", "php"), "-5");
		test.same("an enum", encodedText::decode("E:11:\"Suit:Hearts\";", "php"), "\"Suit::Hearts\"");
		test.same("a class with a format of its own", encodedText::decode("C:1:\"A\":3:{xyz}", "php"),
			"{\"__class\":\"A\",\"__data\":\"xyz\"}");
		for(const char* broken : {"s:3:\"ab\";", "a:2:{i:0;i:1;}", "a:1:{i:0;i:1;", "i:5;i:6;", "i:1.5;", "i:;", "i:-;",
			"s:99999999999999999999:\"a\";"}) {
			test.answers(std::string("broken php ") + broken, test.ft({"decode", "--as", "php", broken}), 1, "not valid php");
		}
	}

	void binaryDocuments(testCase& test) {
		const auto holds = [&test](const std::string& format, const std::string& hex, const std::string& json) {
			test.same(format + " " + json, encodedText::decode(encodedText::decode(hex, "hex"), format), json);
		};
		holds("msgpack", "82a7636f6d70616374c3a6736368656d6100", "{\"compact\":true,\"schema\":0}");
		holds("msgpack", "96ffd1ff00cfffffffffffffffffca3fc00000c0c402ff00",
			"[-1,-256,18446744073709551615,1.5,null,\"0xff00\"]");
		holds("msgpack", "8105d6ff5fee6600", "{\"5\":{\"extension\":-1,\"data\":\"0x5fee6600\"}}");
		holds("cbor", "a26161016162820203", "{\"a\":1,\"b\":[2,3]}");
		holds("cbor", "8a1bffffffffffffffff3bffffffffffffffff3863f93c00f97bfff90001f97c00f97e00fb3ff199999999999af6",
			"[18446744073709551615,-18446744073709551616,-100,1.0,65504.0,5.960464477539063e-8,\"Infinity\",\"NaN\",1.1,null]");
		holds("cbor", "bf61610161629f0203ffff", "{\"a\":1,\"b\":[2,3]}");
		holds("cbor", "7f657374726561646d696e67ff", "\"streaming\"");
		holds("cbor", "c11a514b67b0", "{\"tag\":1,\"value\":1363896240}");
		for(const char* cut : {"82a763", "dd00ffffff", "c100"}) {
			test.answers(std::string("broken msgpack ") + cut, test.ft({"decode", "--as", "hex,msgpack", cut}), 1,
				"not valid msgpack");
		}
		for(const char* cut : {"a261", "9bffffffffffffffff", "5f41", "ff", "1c"}) {
			test.answers(std::string("broken cbor ") + cut, test.ft({"decode", "--as", "hex,cbor", cut}), 1, "not valid cbor");
		}
		test.answers("a document that nests without end",
			test.ft({"decode", "--as", "hex,cbor", text::repeat("81", 20000)}), 1, "not valid cbor");
	}

	void outputFiles(testCase& test) {
		test.answers("bytes go to a file", test.ft({"decode", "--as", "hex", "--to", "a.bin", "00ff10"}), 0,
			"3 bytes written to a.bin");
		test.same("as they are", test.read("a.bin"), std::string("\0\xff\x10", 3));
		test.answers("one there is kept", test.ft({"decode", "--to", "a.bin", "6869"}), 1, "already exists; pass force");
		test.answers("unless force is given", test.ft({"decode", "--force", "--to", "a.bin", "68656c6c6f"}), 0,
			"written to a.bin");
		test.same("and is replaced", test.read("a.bin"), "hello");
		test.write("pixel.gif", "GIF89a" + std::string("\0\1", 2));
		test.answers("a picture as a data: URI", test.ft({"decode", "--encode", "--as", "data", "--file", "pixel.gif"}), 0,
			"\ndata:image/gif;base64,R0lGODlhAAE=");
		test.answers("a jwt has no bytes to write", test.ft({"decode", "--as", "jwt", "--to", "b", "a.b.c"}), 1,
			"is described");
	}

	void openssl(const Strings& arguments) {
		Strings command = {"openssl"};
		command.insert(command.end(), arguments.begin(), arguments.end());
		programAnswer::of(command);
	}

	void certificates(testCase& test) {
		const testCertificate authority({.commonName = "ft authority", .isAuthority = true});
		const testCertificate own({.commonName = "ft.test", .names = {"DNS:ft.test", "DNS:www.ft.test"}, .days = 12,
			.issuer = &authority});
		test.write("chain.pem", own.withKey(authority.certificate()));
		const programAnswer read = test.ft({"decode", "--file", "chain.pem"});
		test.answers("the blocks are counted", read, 0, "decoded pem (auto-detected): 3 blocks");
		for(const char* words : {"certificate of CN=ft.test", "issued by CN=ft authority", "names: ft.test, www.ft.test",
			"expires in 1", "private key: ", "bits, not shown", "sha256 "}) {
			test.check(std::string("pem tells ") + words, read.says(words), read.all());
		}
		test.check("no line of the key is shown", !read.says(text::split("\n", own.key())[1]), read.all());
		const programAnswer asked = programAnswer::of({"openssl", "x509", "-in", test.pathOf("chain.pem"), "-noout",
			"-fingerprint", "-sha256"});
		const std::string fingerprint = text::trim(asked.output.substr(asked.output.find('=') + 1));
		test.check("the fingerprint is that of openssl",
			fingerprint.size() > 64 && read.says(text::lower(text::replace(":", "", fingerprint))), asked.all());
	}

	void damagedBlocks(testCase& test) {
		const std::string good = testCertificate({.commonName = "a.test"}).certificate();
		std::string damaged = testCertificate({.commonName = "b.test"}).certificate();
		damaged.replace(200, 2, "!!");
		test.write("middle.pem", good + damaged + good);
		const programAnswer middle = test.ft({"decode", "--file", "middle.pem"});
		test.answers("a damaged block is counted", middle, 0, "decoded pem (auto-detected): 3 blocks, 1 damaged");
		test.answers("and named", middle, 0, "\nblock 2 (certificate) cannot be read: its base64 is damaged or");
		test.same("and hides none of the others", regex::count("~certificate of CN=a\\.test~", middle.output), 2);
		const std::string cut = good.substr(0, good.size() - 60);
		test.write("cut.pem", good + cut);
		test.answers("one that is cut", test.ft({"decode", "--file", "cut.pem"}), 0, ": 2 blocks, 1 damaged");
		test.write("inner.pem", cut + "\n" + good);
		test.answers("one that is cut before another", test.ft({"decode", "--file", "inner.pem"}), 0, ": 2 blocks, 1 damaged");
		test.write("alone.pem", cut);
		test.answers("and that is all there is", test.ft({"decode", "--file", "alone.pem"}), 1,
			"this is not valid pem: its base64");
	}

	void keys(testCase& test) {
		const std::string key = test.pathOf("new.key");
		openssl({"req", "-new", "-newkey", "rsa:2048", "-nodes", "-subj", "/CN=asked.test", "-keyout", key, "-out",
			test.pathOf("new.csr")});
		openssl({"pkey", "-in", key, "-pubout", "-out", test.pathOf("new.pub")});
		openssl({"pkey", "-in", key, "-aes256", "-passout", "pass:x", "-out", test.pathOf("locked.key")});
		test.answers("a request", test.ft({"decode", "--file", "new.csr"}), 0,
			"certificate request of CN=asked.test\n  key: RSA, 2048 bits");
		test.answers("a public key", test.ft({"decode", "--file", "new.pub"}), 0, "public key: RSA, 2048 bits");
		test.answers("an encrypted key", test.ft({"decode", "--file", "locked.key"}), 0,
			"private key, encrypted with a password");
	}

	void theTool(testCase& test) {
		mcpClient server;
		const mcpClient::reply written = server.call("ft_decode", Json::object({{"text", "hi"}, {"as", "gzip"},
			{"encode", true}, {"to", test.pathOf("hi.gz")}}));
		test.check("the tool writes a file", !written.isError && !test.read("hi.gz").empty(), written.text);
	}

	const testGroup GROUP("decode", {{"known texts", knownTexts}, {"everything comes back", everythingComesBack},
		{"formats are told", formatsAreTold}, {"texts read", readTexts}, {"invalid texts", invalidTexts},
		{"damaged tokens", damagedTokens}, {"hex dumps", hexDumps}, {"words of a mail header", wordsOfAMailHeader},
		{"texts in quotes", textsInQuotes}, {"names to encode", namesToEncode}, {"damaged blocks", damagedBlocks},
		{"compressed data", compressedData}, {"php texts", phpTexts}, {"binary documents", binaryDocuments},
		{"output files", outputFiles}, {"certificates", certificates}, {"keys", keys}, {"the tool", theTool}});
}
