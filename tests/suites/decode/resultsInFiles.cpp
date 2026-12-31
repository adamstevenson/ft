// Where ft decode writes its result, and what it says of bytes and blocks that are only in part what they look like.
#include "encodedText.h"
#include "files.h"
#include "regex.h"
#include "startedProgram.h"
#include "testCase.h"
#include "testCertificates.h"
#include "testEnvironment.h"

#include <random>
#include <sys/stat.h>

namespace {
	std::string modeOf(const testCase& test, const std::string& name) {
		const std::optional<struct stat> status = files::status(test.pathOf(name));
		if(!status) return "none: " + files::lastProblem();
		return text::format("%o", status->st_mode & 07777);
	}

	void keptModes(testCase& test) {
		::umask(022);
		test.write("key.pem", "old", 0600);
		test.answers("a private file is replaced", test.ft({"decode", "--force", "--to", "key.pem", "--as", "hex", "6869"}), 0,
			"2 bytes written to key.pem");
		test.same("with the new bytes", test.read("key.pem"), "hi");
		test.same("and stays private", modeOf(test, "key.pem"), "600");
		test.answers("a new file", test.ft({"decode", "--to", "new.txt", "--as", "hex", "6869"}), 0, "written to new.txt");
		test.same("has the mode the umask leaves", modeOf(test, "new.txt"), "644");
		test.answers("one that force would replace", test.ft({"decode", "--force", "--to", "forced.txt", "--as", "hex",
			"6869"}), 0, "written to forced.txt");
		test.same("has it too", modeOf(test, "forced.txt"), "644");
	}

	void linksStay(testCase& test) {
		test.write("real/data.txt", "old", 0640);
		test.makeLink("real/data.txt", "link.txt");
		test.answers("a link to a file needs force", test.ft({"decode", "--to", "link.txt", "--as", "hex", "6869"}), 1,
			"link.txt already exists; pass force to replace it");
		test.answers("with it the path given is named", test.ft({"decode", "--force", "--to", "link.txt", "--as", "hex",
			"6869"}), 0, "2 bytes written to link.txt");
		test.check("the link stays one", files::isLink(test.pathOf("link.txt")));
		test.same("the file it leads to is written", test.read("real/data.txt"), "hi");
		test.same("and keeps its mode", modeOf(test, "real/data.txt"), "640");
	}

	void deadEnds(testCase& test) {
		test.makeLink("gone.txt", "dangling.txt");
		test.makeLink("loop.txt", "loop.txt");
		for(const Strings& force : {Strings{}, Strings{"--force"}}) {
			const auto written = [&](const std::string& to) {
				Strings command = {"decode", "--to", to, "--as", "hex", "6869"};
				command.insert(command.end() - 1, force.begin(), force.end());
				return test.ft(command);
			};
			const std::string how = text::join("", force);
			test.answers("a link to nothing is refused " + how, written("dangling.txt"), 1,
				"dangling.txt is a broken symlink to gone.txt; nothing was written");
			test.answers("and a loop " + how, written("loop.txt"), 1, "loop.txt is a symlink loop");
		}
		test.check("the link is still there", files::isLink(test.pathOf("dangling.txt")));
		test.check("and nothing is made behind it", !files::exists(test.pathOf("gone.txt")));
	}

	// The hundredths of a second a process has worked for.
	long long workOf(const startedProgram& program) {
		const std::string status = files::read("/proc/" + program.pidText() + "/stat").value_or("");
		const std::size_t end = status.rfind(") ");
		if(end == text::npos) return 0;
		constexpr std::size_t USER_TIME = 11;
		const Strings fields = text::split(" ", status.substr(end + 2));
		if(fields.size() <= USER_TIME) return 0;
		return text::toInteger(fields[USER_TIME]);
	}

	void madeMeanwhile(testCase& test) {
		std::mt19937 random(7);
		std::string bytes;
		for(int index = 0; index < 12000000; index++) bytes += static_cast<char>(random() & 0xFF);
		test.write("large.bin", bytes);
		startedProgram packing({builtPrograms::path("ft"), "decode", "--encode", "--as", "xz", "--to", "out.xz", "--file",
			"large.bin"}, {.keepsErrors = true});
		waitFor([&packing]() { return workOf(packing) >= 15 || !packing.isRunning(); });
		test.check("it is still at work", packing.isRunning() && !files::exists(test.pathOf("out.xz")));
		test.write("out.xz", "of another program");
		const process::ending ending = packing.ending(100);
		test.same("a file made while it worked is not replaced", ending.exit, 1);
		test.check("and force is named", text::contains(packing.errors(), "out.xz already exists; pass force to replace it"),
			packing.errors());
		test.same("the file is as it was", test.read("out.xz"), "of another program");
		test.same("and nothing is left beside it", static_cast<long long>(files::matching(test.pathOf(".ft-*")).size()), 0);
	}

	programAnswer openssl(const Strings& arguments) {
		Strings command = {"openssl"};
		command.insert(command.end(), arguments.begin(), arguments.end());
		return programAnswer::of(command);
	}

	// The PEM block with a number for its curve that names none.
	std::string withUnknownCurve(testCase& test, const std::string& pem) {
		const std::string curve = "\x2A\x86\x48\xCE\x3D\x03\x01\x07";
		const std::string unknown = "\x2A\x86\x48\xCE\x3D\x03\x01\x7F";
		const Strings lines = text::split("\n", text::trim(pem));
		if(lines.size() < 3) test.stop("openssl made no PEM: " + pem);
		const std::string body = text::join("", Strings(lines.begin() + 1, lines.end() - 1));
		const std::string bytes = encodedText::decode(body, "base64");
		if(text::countOf(bytes, curve) != 1) test.stop("the block names its curve not once");
		const std::string changed = encodedText::encode(text::replace(curve, unknown, bytes), "base64");
		std::string block = lines.front() + "\n";
		for(std::size_t offset = 0; offset < changed.size(); offset += 64) block += changed.substr(offset, 64) + "\n";
		return block + lines.back() + "\n";
	}

	void unknownCurves(testCase& test) {
		const Strings asked = {"req", "-new", "-newkey", "ec", "-pkeyopt", "ec_paramgen_curve:prime256v1", "-nodes", "-subj",
			"/CN=curve.test", "-keyout", test.pathOf("curve.key")};
		Strings certificate = asked;
		certificate.insert(certificate.end(), {"-x509", "-out", test.pathOf("known.pem")});
		Strings request = asked;
		request.insert(request.end(), {"-out", test.pathOf("known.csr")});
		openssl(certificate);
		openssl(request);
		test.write("unknown.pem", withUnknownCurve(test, test.read("known.pem")));
		test.write("unknown.csr", withUnknownCurve(test, test.read("known.csr")));
		test.answers("a known curve", test.ft({"decode", "--file", "known.pem"}), 0, "  key: EC, 256 bits\n");
		const programAnswer read = test.ft({"decode", "--file", "unknown.pem"});
		test.answers("a certificate on an unknown curve is read", read, 0, "certificate of CN=curve.test\n");
		test.answers("and its key has no known kind", read, 0, "  key: of an unknown kind\n");
		test.answers("so has that of a request", test.ft({"decode", "--file", "unknown.csr"}), 0,
			"certificate request of CN=curve.test\n  key: of an unknown kind\n");
	}

	void trustedCertificates(testCase& test) {
		test.write("own.pem", testCertificate({.commonName = "trusted.test"}).certificate());
		openssl({"x509", "-in", test.pathOf("own.pem"), "-trustout", "-addtrust", "serverAuth", "-out",
			test.pathOf("trusted.pem")});
		test.check("it carries trust settings", text::contains(test.read("trusted.pem"), "BEGIN TRUSTED CERTIFICATE"));
		const auto digestOf = [&test](const std::string& name) {
			const programAnswer read = test.ft({"decode", "--file", name});
			const std::optional<regex::match> found = regex::first("~sha256 ([0-9a-f]{64})~", read.output);
			if(!found) test.stop("no sha256 of " + name + ": " + read.all());
			return (*found)[1];
		};
		test.same("the digest is that of the certificate alone", digestOf("trusted.pem"), digestOf("own.pem"));
	}

	void binaryBytes(testCase& test) {
		test.write("random.bin", "\xE9\x01\xFA\x02\xC7\x1F\xF4 \xE1\x10\xD3");
		const programAnswer binary = test.ft({"decode", "--file", "random.bin"});
		test.answers("bytes with control characters look binary", binary, 2,
			"this looks like binary data in no format ft can tell; pass as: base64");
		test.check("and nobody is told to rewrite them", !binary.says("charset") && !binary.says("ft_encoding"),
			binary.all());
		test.write("menu.txt", "th\xE9\t1\r\n\f\x1B[1mcaf\xE9\x1B[0m\n");
		test.answers("a text with colors and pages is one", test.ft({"decode", "--file", "menu.txt"}), 2,
			"this is plain text in a charset other than UTF-8");
	}

	void likeCompressed(testCase& test) {
		const std::string bytes = "\x1F\x8B\x08\x01\xDE\xAD\xBE\xEF";
		const std::string note = "note: the bytes begin like gzip but do not unpack as it, so they are given as they are";
		const programAnswer shown = test.ft({"decode", "1f8b0801deadbeef"});
		test.answers("bytes that begin like gzip are given", shown, 0,
			"decoded hex (auto-detected): 8 bytes, binary; the first 8 as hex\n1f 8b 08 01 de ad be ef\n");
		test.answers("and it is said why they are not unpacked", shown, 0, note);
		const programAnswer written = test.ft({"decode", "--to", "out.bin", "H4sIAd6tvu8="});
		test.answers("those in base64 go to a file", written, 0, "decoded base64 (auto-detected): 8 bytes written to out.bin");
		test.answers("with the note", written, 0, note);
		test.same("as they are", test.read("out.bin"), bytes);
		test.write("cut.gz", bytes);
		test.answers("a damaged file has no outer format to give", test.ft({"decode", "--file", "cut.gz"}), 1,
			"this is not valid gzip");
	}

	const testGroup GROUP("decode", {{"a replaced file keeps its mode", keptModes}, {"links stay", linksStay},
		{"links that lead nowhere", deadEnds}, {"a file made meanwhile", madeMeanwhile},
		{"keys on unknown curves", unknownCurves}, {"trusted certificates", trustedCertificates},
		{"binary bytes are no text", binaryBytes}, {"bytes like compressed ones", likeCompressed}});
}
