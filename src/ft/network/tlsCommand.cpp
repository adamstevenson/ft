#include "argParser.h"
#include "certificateCheck.h"
#include "commands.h"
#include "fail.h"
#include "ftReport.h"
#include "networkTarget.h"
#include "tcpConnection.h"
#include "tlsHandshake.h"
#include "wallClock.h"
#include "wording.h"

namespace {
	constexpr int SECONDS = 10;
	constexpr int DEFAULT_PORT = 443;
	constexpr std::size_t FIELD_WIDTH = 12;
	const std::string USAGE = "usage: ft tls [flags] <host>";

	class tlsCommand : public ftCommand {
	public:
		std::string name() const override;
		std::string summary() const override;
		std::string helpText() const override;
		Json spec() const override;
		int run(const Strings& arguments) override;
	};

	std::string addressFor(const flagValues& flags, const std::string& host) {
		if(!flags.has("--ip")) return host;
		const std::string address = text::trim(flags.text("--ip"), " []");
		if(!networkTarget::isAddress(address)) {
			fail("ip takes an address such as 192.0.2.1, not '" + flags.text("--ip") + "'");
		}
		return address;
	}

	trustStore trustFor(const flagValues& flags) {
		if(flags.has("--ca-file")) return trustStore::file(flags.text("--ca-file"));
		return trustStore::system();
	}

	void writeField(const std::string& name, const std::string& shown, const std::string& data) {
		ftReport::row(text::padRight(name + ":", FIELD_WIDTH) + shown + "\n", data);
	}

	std::string isoDate(long long time) {
		return wallClock::format("Y-m-d\\TH:i:s\\Z", time, "UTC");
	}

	void writeValidity(const certificateCheck& check) {
		const std::string dates = certificateCheck::date(check.validFrom()) + " to "
			+ certificateCheck::date(check.validTo());
		writeField("valid", dates + " (" + check.expiryText() + ")", "not_before\t" + isoDate(check.validFrom())
			+ "\nnot_after\t" + isoDate(check.validTo()) + "\ndays_left\t" + std::to_string(check.daysLeft()) + "\n");
	}

	void writeNames(const certificateCheck& check) {
		const std::string& requested = check.requestedName();
		const std::string matching = check.matchingName();
		std::string match = requested + " matches " + matching;
		std::string matches = "yes";
		if(text::lower(matching) == requested) match = requested + " matches";
		if(matching.empty()) {
			match = requested + " does not match";
			matches = "no";
		}
		std::string data;
		for(const std::string& name : check.names()) data += "name\t" + name + "\n";
		writeField("names", briefList::of(check.names()) + "; " + match, data + "matches\t" + matches + "\n");
	}

	void writeVerification(const certificateCheck& check) {
		const orderedMap<std::string, std::string> problems = check.problems();
		if(problems.empty()) {
			writeField("verified", "yes, against " + check.trustLabel(), "verifies\tyes\n");
			return;
		}
		std::string data = "verifies\tno\n";
		for(const std::string& kind : problems.keys()) data += "problem\t" + kind + "\n";
		writeField("verified", "no: " + text::join(", ", problems.values()), data);
	}

	// The verdict sentence, then one field per line, each with its raw data.
	void writeReport(const std::string& label, const certificateCheck& check, const tlsHandshake& handshake) {
		ftReport::verdict(label + ": certificate for " + check.holder() + ", " + check.expiryText() + "; "
			+ check.verdict());
		writeField("subject", check.subject(), "subject\t" + check.subject() + "\n");
		writeField("issuer", check.issuer(), "issuer\t" + check.issuer() + "\n");
		writeValidity(check);
		writeNames(check);
		const Strings chain = check.chainNames();
		writeField("chain", quantity::of(chain.size(), "certificate", "certificates") + ": "
			+ text::join(" ← ", chain), "chain\t" + std::to_string(chain.size()) + "\n");
		writeVerification(check);
		writeField("connection", handshake.protocol + " " + handshake.cipher + " (" + std::to_string(handshake.bits)
			+ "-bit), handshake in " + std::to_string(handshake.milliseconds) + " ms",
			"protocol\t" + handshake.protocol + "\ncipher\t" + handshake.cipher + "\n");
	}
}

commands::Made commands::tls() {
	return std::make_unique<tlsCommand>();
}

std::string tlsCommand::name() const {
	return "tls";
}

std::string tlsCommand::summary() const {
	return "a server's TLS certificate: names, dates, expiry, chain, whether it verifies and why not";
}

std::string tlsCommand::helpText() const {
	return USAGE + "\n\n"
		"Connects, completes a TLS handshake and reads the certificate whatever it is, then judges it as a\n"
		"client would: the dates against the clock, its names against the name asked for (servername,\n"
		"else host), and the chain against the system CA store, naming each reason it fails. --ip connects\n"
		"to one address while asking for host, as a dev vhost or a CDN origin needs. No connection or no\n"
		"handshake is one sentence and exit 2.\n\n"
		+ argParser::optionsHelp(spec());
}

Json tlsCommand::spec() const {
	return Json::object({
		{"tool", "tls"},
		{"base", false},
		{"input", nullptr},
		{"data", "field, value"},
		{"examples", Json::list({
			Json::object({{"args", Json::list({"--port", "{tlsPort}", "--servername", "ft.test", "127.0.0.1"})},
				{"needs", "tlsServer"},
				{"expect", "result"}}),
			Json::object({{"args", Json::list({"--port", "1", "127.0.0.1"})}, {"expect", "noResult"}}),
		})},
		{"description", "A server's TLS certificate (openssl s_client): "
			"subject, issuer, expiry, names and whether the one asked matches, chain, "
			"whether it verifies and why not, protocol, cipher. No handshake: exit 2."},
		{"params", Json::object({
			{"host", Json::object({{"type", "string"}, {"cli", "positional"}, {"required", true},
				{"description", "Host or IP (host:port too)"}})},
			{"port", Json::object({{"type", "integer"}, {"cli", "--port"}, {"placeholder", "n"},
				{"description", "Default 443"}})},
			{"servername", Json::object({{"type", "string"}, {"cli", "--servername"}, {"placeholder", "name"},
				{"description", "SNI name to ask for and check; default host"}})},
			{"ip", Json::object({{"type", "string"}, {"cli", "--ip"}, {"placeholder", "address"},
				{"description", "Address to connect to"}})},
			{"ca_file", Json::object({{"type", "string"}, {"cli", "--ca-file"}, {"placeholder", "path"}, {"mcp", false},
				{"description", "Trust this CA file in place of the system store"}})},
		})},
		{"okExits", Json::list({FT_OK, FT_NO_MATCH})},
		{"records", true},
	});
}

int tlsCommand::run(const Strings& arguments) {
	const auto [flags, given] = argParser::parseSpec(spec(), arguments);
	if(given.size() != 1) fail(USAGE);
	const networkTarget target = networkTarget::parse(given[0], flags.text("--port"), DEFAULT_PORT);
	const std::string address = addressFor(flags, target.host);
	std::string label = networkTarget::endpoint(target.host, target.port);
	if(address != target.host) label += " at " + address;
	const std::string serverName = flags.text("--servername", target.host);
	const trustStore trust = trustFor(flags);
	const networkAttempt connection = tcpConnection::open(address, target.port, SECONDS);
	if(!connection.succeeded()) {
		return ftReport::noResult(label + ": could not connect: " + address + " " + connection.text);
	}
	const tlsHandshake handshake = tlsHandshake::on(connection.socket.descriptor(), serverName, SECONDS);
	if(!handshake.completed) {
		return ftReport::noResult(label + ": connected, but the TLS handshake failed: " + handshake.failure);
	}
	writeReport(label, certificateCheck(handshake.chain, serverName, trust), handshake);
	return FT_OK;
}
