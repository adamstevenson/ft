// Bodies that come compressed: each encoding whole, cut in half and damaged, and answers that are no HTTP at all.
#include "compression.h"
#include "fakeServers.h"
#include "files.h"
#include "testCase.h"

namespace {
	const std::string UNFINISHED = "the answer broke off: the compressed body ends before its end";
	const std::string MISNAMED = "the answer broke off: the body is not in the encoding its header names";

	std::string lines() {
		std::string text;
		for(int number = 1; number <= 40000; number++) text += "line " + std::to_string(number * 7919 % 100003) + "\n";
		return text;
	}

	std::string packedAs(const std::string& format, const std::string& text) {
		return compression::packed(byteStream::ofText(text), format)->rest();
	}

	// An answer that ends with its connection, and one that says how long it is.
	std::string unmeasured(const std::string& encoding, const std::string& body) {
		return "HTTP/1.1 200 OK\r\nContent-Type: text/plain\r\nContent-Encoding: " + encoding + "\r\n\r\n" + body;
	}

	std::string measured(const std::string& encoding, const std::string& body) {
		return "HTTP/1.1 200 OK\r\nContent-Length: " + std::to_string(body.size()) + "\r\nContent-Encoding: " + encoding
			+ "\r\n\r\n" + body;
	}

	// Sends these bytes, whatever is asked.
	fakeServer sending(const std::string& answer) {
		return fakeServer([answer](servedConnection& connection) {
			std::string received;
			while(!text::contains(received, "\r\n\r\n")) {
				const std::string bytes = connection.read(4096);
				if(bytes.empty()) return;
				received += bytes;
			}
			connection.write(answer);
		});
	}

	struct encoding {
		std::string name;
		std::string format;
	};

	const std::vector<encoding> ENCODINGS = {{"gzip", "gzip"}, {"x-gzip", "gzip"}, {"deflate", "zlib"},
		{"deflate", "deflate"}, {"br", "brotli"}, {"zstd", "zstd"}};

	void wholeBodies(testCase& test) {
		const std::string text = lines();
		for(const auto& [name, format] : ENCODINGS) {
			const fakeServer site = sending(unmeasured(name, packedAs(format, text)));
			const programAnswer saved = test.ft({"http", "--save", format, "--force", site.url()});
			test.check("a whole body of " + name + " in " + format + " is saved unpacked",
				saved.exit == 0 && saved.says("the whole body") && test.read(format) == text, saved.all());
		}
		const fakeServer twice = sending(unmeasured("gzip, br", packedAs("brotli", packedAs("gzip", text))));
		const programAnswer both = test.ft({"http", "--save", "twice", twice.url()});
		test.check("and so is one packed twice", both.exit == 0 && test.read("twice") == text, both.all());
	}

	void halfBodies(testCase& test) {
		const std::string text = lines();
		for(const auto& [name, format] : ENCODINGS) {
			const std::string packed = packedAs(format, text);
			const std::string half = packed.substr(0, packed.size() / 2);
			for(const std::string& answer : {unmeasured(name, half), measured(name, half)}) {
				const fakeServer site = sending(answer);
				const std::string label = "half a body of " + name + " in " + format;
				test.answers(label + " is said to be unfinished", test.ft({"http", site.url()}), 0, UNFINISHED);
				test.answers(label + " is shown as far as it goes", test.ft({"http", site.url()}), 0,
					"line 7919\nline 15838\n");
				test.answers(label + " is not saved", test.ft({"http", "--save", "half", site.url()}), 1,
					"the body was not saved to half, as the answer broke off");
				test.check("and leaves no file", !files::exists("half"));
			}
		}
	}

	void emptyBodies(testCase& test) {
		for(const std::string status : {"200 OK", "204 No Content", "304 Not Modified"}) {
			const fakeServer site = sending("HTTP/1.1 " + status + "\r\nContent-Encoding: gzip\r\n\r\n");
			const programAnswer empty = test.ft({"http", site.url()});
			test.check("a " + status + " without a body did not break off", empty.exit == 0 && empty.says(status)
				&& !empty.says("broke off"), empty.all());
		}
		const fakeServer site = sending("HTTP/1.1 200 OK\r\nContent-Encoding: gzip\r\nContent-Length: 500\r\n\r\n");
		const programAnswer head = test.ft({"http", "--method", "HEAD", site.url()});
		test.check("nor did an answer to HEAD", head.exit == 0 && !head.says("broke off"), head.all());
	}

	void misnamedBodies(testCase& test) {
		const fakeServer unknown = sending(measured("compress", "\x1f\x9d packed"));
		test.answers("an encoding that is not known is named", test.ft({"http", unknown.url()}), 0,
			"the body is as it came: its header names the encoding 'compress'");
		for(const std::string name : {"aws-chunked", "utf-8", "gzip, x-own"}) {
			const fakeServer site = sending(measured(name, "as it came\n"));
			const programAnswer saved = test.ft({"http", "--save", "raw", "--force", site.url()});
			test.check("a body in " + name + " is shown and saved as it came", saved.exit == 0
				&& saved.says("\nas it came") && test.read("raw") == "as it came\n", saved.all());
		}
		const fakeServer plain = sending(measured("none", "as it is\n"));
		test.answers("none stands for a body as it is", test.ft({"http", plain.url()}), 0, "as it is");
		const fakeServer damaged = sending(measured("gzip, br", packedAs("brotli", "no gzip at all")));
		test.answers("damage below another encoding is told", test.ft({"http", damaged.url()}), 0, MISNAMED);
		const fakeServer many = sending(measured(text::repeat("gzip, ", 6) + "gzip", packedAs("gzip", "x")));
		test.answers("a body is not unpacked over and over", test.ft({"http", many.url()}), 0, MISNAMED);
	}

	void otherProtocols(testCase& test) {
		const std::string reason = "what answers on that port does not speak HTTP";
		const fakeServer shell = sending("SSH-2.0-OpenSSH_9.6\r\n");
		const programAnswer asked = test.ft({"http", shell.url()});
		test.check("http says when a server speaks another protocol", asked.exit == 2 && asked.says(reason)
			&& !asked.says("neither http nor https"), asked.all());
		const programAnswer waited = test.ft({"wait", "--http", shell.url(), "--timeout", "1"});
		test.check("and so does wait", waited.exit == 2 && waited.says(reason), waited.all());
	}

	const testGroup GROUP("data", {{"whole packed bodies", wholeBodies}, {"half packed bodies", halfBodies},
		{"empty packed bodies", emptyBodies}, {"packed bodies in another encoding", misnamedBodies},
		{"servers of other protocols", otherProtocols}});
}
