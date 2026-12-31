#include "argParser.h"
#include "certificateCheck.h"
#include "commands.h"
#include "fail.h"
#include "ftReport.h"
#include "hostNames.h"
#include "networkTarget.h"
#include "portHolders.h"
#include "tcpConnection.h"
#include "tlsHandshake.h"
#include "toolMentions.h"
#include "wallClock.h"
#include "wording.h"

#include <algorithm>
#include <optional>

namespace {
	constexpr int DEFAULT_TIMEOUT = 3;
	constexpr int MAX_TIMEOUT = 30;
	// Addresses of a name that are tried, and the most while none of those has answered.
	constexpr std::size_t USUAL_ADDRESSES = 4;
	constexpr std::size_t MOST_ADDRESSES = 16;
	constexpr int TLS_PORT = 443;

	class reachCommand : public ftCommand {
	public:
		std::string name() const override;
		std::string summary() const override;
		std::string helpText() const override;
		Json spec() const override;
		int run(const Strings& arguments) override;
	};

	struct addressAttempt {
		std::string address;
		networkAttempt attempt;
	};

	// What trying one target came to.
	struct targetProbe {
		std::string where;
		std::string sentence;
		// Whether a connection was made or a reply came, and whether the target was reached: a TLS target also needs
		// its handshake.
		bool connected = false;
		bool reached = false;
		// The report of the name's lookup, '' for an address.
		std::string lookup;
		bool lookupTimedOut = false;
		std::vector<addressAttempt> attempts;
		std::string handshake;
	};

	// A bare port with host given is host:port, so the ports a config lists are tested as they are piped.
	networkTarget targetOf(std::string given, const flagValues& flags) {
		if(flags.has("--host") && text::isDigits(given)) given = networkTarget::endpoint(flags.text("--host"), given);
		const networkTarget target = networkTarget::parse(given, flags.text("--port"), 0,
			networkTarget::portChoice::text);
		if(target.port == 0) fail("give a port: host:port, port (--port), a bare port with host, or an http(s):// URL");
		return target;
	}

	// An address needs no lookup; a name gets the addresses programs here would get. Until one is tried the probe's
	// sentence is the one a name without an address gets.
	Strings resolve(const std::string& host, targetProbe& probe) {
		if(networkTarget::isAddress(host)) return {host};
		const systemResolver::lookedUp lookup = systemResolver::lookup(host);
		const std::string milliseconds = std::to_string(lookup.milliseconds) + " ms";
		probe.lookup = "resolved " + host + " in " + milliseconds + ": " + briefList::of(lookup.addresses) + "\n";
		probe.sentence = "cannot reach " + probe.where + ": " + host
			+ " does not resolve on this machine (getent ahosts found nothing in "
			+ milliseconds + ")";
		probe.lookupTimedOut = lookup.timedOut;
		if(lookup.timedOut) {
			probe.sentence = "cannot reach " + probe.where + ": the lookup got no answer within "
				+ std::to_string(systemResolver::LONGEST_SECONDS) + " s";
		}
		return lookup.addresses;
	}

	// Whether to try another address of the target, begun at a moment. Those past the usual number get only what time
	// the first left over, so silent ones do not make the answer later.
	bool triesAnother(const targetProbe& probe, double began, int timeout) {
		const std::size_t tried = probe.attempts.size();
		if(tried < USUAL_ADDRESSES) return true;
		const bool hasAnswer = std::any_of(probe.attempts.begin(), probe.attempts.end(),
			[](const addressAttempt& made) { return made.attempt.succeeded(); });
		const bool hasTime = wallClock::preciseNow() - began < static_cast<double>(USUAL_ADDRESSES) * timeout;
		return !hasAnswer && hasTime && tried < MOST_ADDRESSES;
	}

	// "; 3 more addresses not tried", '' when every one was.
	std::string untriedWords(const Strings& addresses, const targetProbe& probe) {
		const std::size_t untried = addresses.size() - probe.attempts.size();
		if(untried == 0) return "";
		return "; " + quantity::of(untried, "more address", "more addresses") + " not tried";
	}

	// "10.0.0.2 refused the connection" for each address that did not take the connection.
	std::string failures(const std::vector<addressAttempt>& attempts) {
		Strings failures;
		for(const auto& [address, attempt] : attempts) {
			if(!attempt.succeeded()) failures.push_back(address + " " + attempt.text);
		}
		return text::join("; ", failures);
	}

	// When this machine refused the TCP connect while a UDP socket holds the port here, the service may speak UDP
	// only: "; a UDP socket holds port 5353 here, listening on ... pid 12 ...".
	std::string udpHolder(const std::vector<addressAttempt>& attempts, int port) {
		const bool refusedHere = std::any_of(attempts.begin(), attempts.end(), [](const addressAttempt& tried) {
			return tried.attempt.outcome == "refused" && localAddresses::holds(tried.address);
		});
		if(!refusedHere) return "";
		const portHolders holders = portHolders::onPort(port, {"udp", "udp6"});
		if(!holders.isHeld()) return "";
		return "; but a UDP socket holds port " + std::to_string(port) + " here, " + holders.holding()
			+ ": try udp=true";
	}

	// "; listening on 127.0.0.1 (tcp), pid 1234 ./server" when the address is this machine's own: that a port answers
	// does not say which program answers. '' for another machine's.
	std::string localHolder(const std::string& address, int port) {
		if(!localAddresses::holds(address)) return "";
		const portHolders holders = portHolders::onPort(port, socketTable::TCP);
		if(!holders.isHeld()) return "";
		return "; " + holders.holding();
	}

	std::string handshakeSentence(const tlsHandshake& handshake, const std::string& host) {
		const std::string milliseconds = std::to_string(handshake.milliseconds) + " ms: ";
		if(!handshake.completed) return "TLS handshake failed after " + milliseconds + handshake.failure;
		const certificateCheck check(handshake.chain, host, trustStore::system());
		const std::string sentence = "TLS handshake completed in " + milliseconds
			+ handshake.protocol + " " + handshake.cipher
			+ "; the certificate " + check.verdict();
		if(check.problems().empty()) return sentence;
		return sentence + toolMentions::advice(" (ft_tls shows it)");
	}

	// Tries the target's addresses in turn, each a row of the probe. The first that takes the connection gets a
	// handshake too, when the target speaks TLS.
	std::optional<tlsHandshake> connectToEach(const Strings& addresses, const networkTarget& target, int timeout,
			targetProbe& probe) {
		const bool speaksTls = target.tls || target.port == TLS_PORT;
		std::optional<tlsHandshake> handshake;
		const double began = wallClock::preciseNow();
		for(const std::string& address : addresses) {
			if(!triesAnother(probe, began, timeout)) break;
			networkAttempt attempt = tcpConnection::open(address, target.port, timeout);
			if(speaksTls && attempt.succeeded() && !handshake) {
				handshake = tlsHandshake::on(attempt.socket.descriptor(), target.host, timeout);
			}
			// Closed before the next is opened, since a server may take one connection at a time.
			attempt.socket = openSocket();
			probe.attempts.push_back({address, std::move(attempt)});
		}
		return handshake;
	}

	targetProbe tcpProbe(const networkTarget& target, int timeout) {
		targetProbe probe;
		probe.where = networkTarget::endpoint(target.host, target.port);
		const Strings addresses = resolve(target.host, probe);
		if(addresses.empty()) return probe;
		const std::optional<tlsHandshake> handshake = connectToEach(addresses, target, timeout, probe);
		const std::string failed = failures(probe.attempts);
		const auto first = std::find_if(probe.attempts.begin(), probe.attempts.end(),
			[](const addressAttempt& tried) { return tried.attempt.succeeded(); });
		if(first == probe.attempts.end()) {
			probe.sentence = "cannot reach " + probe.where + ": " + failed + untriedWords(addresses, probe)
				+ udpHolder(probe.attempts, target.port);
			return probe;
		}
		probe.connected = true;
		probe.reached = true;
		probe.sentence = "connected to " + networkTarget::endpoint(first->address, target.port) + " in "
			+ std::to_string(first->attempt.milliseconds) + " ms";
		if(!failed.empty()) probe.sentence += " (" + failed + ")";
		probe.sentence += localHolder(first->address, target.port);
		if(handshake) {
			probe.handshake = handshakeSentence(*handshake, target.host);
			probe.reached = handshake->completed;
		}
		return probe;
	}

	// A datagram to each address in turn until one replies.
	targetProbe udpProbe(const networkTarget& target, const std::string& payload, int timeout) {
		targetProbe probe;
		probe.where = "udp " + networkTarget::endpoint(target.host, target.port);
		const Strings addresses = resolve(target.host, probe);
		if(addresses.empty()) return probe;
		const double began = wallClock::preciseNow();
		for(const std::string& address : addresses) {
			if(!triesAnother(probe, began, timeout)) break;
			probe.attempts.push_back({address, udpExchange::with(address, target.port, payload, timeout)});
			const networkAttempt& attempt = probe.attempts.back().attempt;
			if(!attempt.succeeded()) continue;
			probe.sentence = "udp " + networkTarget::endpoint(address, target.port) + " " + attempt.text;
			probe.connected = true;
			probe.reached = true;
			return probe;
		}
		probe.sentence = "no reply from " + probe.where + ": " + failures(probe.attempts)
			+ untriedWords(addresses, probe);
		return probe;
	}

	std::string attemptData(const addressAttempt& tried) {
		return tried.address + "\t" + std::to_string(tried.attempt.milliseconds) + "\t" + tried.attempt.outcome + "\n";
	}

	// The lookup and a row per address; one address given as such needs no more than the sentence, so its row goes to
	// the data alone.
	int reportOne(const targetProbe& probe) {
		if(!probe.connected) return ftReport::noResult(probe.sentence);
		ftReport::verdict(probe.sentence);
		ftReport::label(probe.lookup);
		for(const addressAttempt& tried : probe.attempts) {
			std::string shown;
			if(!probe.lookup.empty()) {
				shown = "  " + text::padRight(tried.address, 15) + " " + tried.attempt.text + "\n";
			}
			ftReport::row(shown, attemptData(tried));
		}
		if(!probe.handshake.empty()) ftReport::label(probe.handshake + "\n");
		if(!probe.reached) return FT_NO_MATCH;
		return FT_OK;
	}

	// Why a target was not reached, in the words its sentence uses: refused, timed out, no route, ... for its first
	// failed address; a TCP connection whose TLS handshake failed; a lookup that timed out; unresolved when it had no
	// address.
	std::string unreachedOutcome(const targetProbe& probe) {
		if(probe.connected) return "TLS handshake failed";
		if(probe.attempts.empty() && probe.lookupTimedOut) return "lookup timed out";
		if(probe.attempts.empty()) return "unresolved";
		return text::replace("-", " ", probe.attempts[0].attempt.outcome);
	}

	// Why no target was reached, a sentence each: one that took the connection failed at its handshake.
	std::string noneReached(const std::vector<targetProbe>& probes) {
		Strings sentences;
		for(const targetProbe& probe : probes) {
			std::string sentence = probe.sentence;
			if(!probe.handshake.empty()) sentence += ", but the " + probe.handshake;
			sentences.push_back(sentence);
		}
		return "reached none of " + std::to_string(probes.size()) + ": " + text::join("; ", sentences);
	}

	// "1 of 3 reached: 127.0.0.1:9001; refused (2): 127.0.0.1:9002, 127.0.0.1:9003", then each target's sentence, its
	// handshake, and its attempts' data. The verdict groups the unreached by outcome, since a list read off the
	// per-target lines alone has left one out.
	int reportSeveral(const std::vector<targetProbe>& probes) {
		Strings reached;
		orderedMap<std::string, Strings> unreached;
		for(const targetProbe& probe : probes) {
			if(probe.reached) {
				reached.push_back(probe.where);
			} else {
				unreached[unreachedOutcome(probe)].push_back(probe.where);
			}
		}
		if(reached.empty()) return ftReport::noResult(noneReached(probes));
		std::string verdict = std::to_string(reached.size()) + " of " + std::to_string(probes.size()) + " reached: "
			+ text::join(", ", reached);
		for(const auto& [outcome, targets] : unreached) {
			verdict += "; " + outcome + " (" + std::to_string(targets.size()) + "): " + text::join(", ", targets);
		}
		ftReport::verdict(verdict);
		for(const targetProbe& probe : probes) {
			ftReport::label(probe.sentence + "\n");
			if(!probe.handshake.empty()) ftReport::label("  " + probe.handshake + "\n");
			for(const addressAttempt& tried : probe.attempts) ftReport::row("", attemptData(tried));
		}
		return FT_OK;
	}
}

commands::Made commands::reach() {
	return std::make_unique<reachCommand>();
}

std::string reachCommand::name() const {
	return "reach";
}

std::string reachCommand::summary() const {
	return "can this machine reach host:port: name resolution, a timed TCP connect per address, a TLS handshake";
}

std::string reachCommand::helpText() const {
	return "usage: ft reach [flags] <host:port | url>...\n\n"
		"Resolves the host as programs here do (getent ahosts, /etc/hosts included) and times it, then\n"
		"makes a timed TCP connect to each address and says what happened: connected, refused, timed\n"
		"out, no route. An https URL or port 443 also gets a TLS handshake and a certificate verdict.\n"
		"--udp sends one datagram (--payload, default a newline) to each address in turn and reports\n"
		"the reply's bytes, a refusal, or no reply. A TCP connect refused here while a UDP socket holds\n"
		"the port says so and names the holder. A connection to this machine names the listening process.\n"
		"Several targets are tried one after another: a verdict over them, then a sentence each.\n"
		"Exit 0 when a connection was made, 2 when none was, 1 for misuse.\n\n"
		+ argParser::optionsHelp(spec());
}

Json reachCommand::spec() const {
	return Json::object({
		{"tool", "reach"},
		{"base", false},
		{"input", nullptr},
		{"primaryList", "targets"},
		{"data", "address, milliseconds, outcome"},
		{"examples", Json::list({
			Json::object({{"args", Json::list({"127.0.0.1:{port}"})}, {"needs", "listeningPort"},
				{"expect", "result"}}),
			Json::object({{"args", Json::list({"127.0.0.1:1"})}, {"expect", "noResult"}}),
		})},
		{"description", "Can this machine connect to host:port (nc -zv): "
			"connected in N ms, refused, timed out or no route, per address; "
			"https adds a TLS verdict. targets=[...] tests several; udp=true sends payload. "
			"Not reached: exit 2."},
		{"requiredOneOf", Json::list({"target", "targets"})},
		{"params", Json::object({
			{"target", Json::object({{"type", "string"}, {"cli", "positional"},
				{"description", "host:port, [v6]:port, or an http(s) URL"}})},
			{"targets", Json::object({{"type", "array"}, {"cli", "positional"}, {"terse", true},
				{"description", "Several targets"}})},
			{"port", Json::object({{"type", "integer"}, {"cli", "--port"}, {"placeholder", "n"},
				{"description", "Port, when target has none"}})},
			{"host", Json::object({{"type", "string"}, {"cli", "--host"}, {"placeholder", "name"},
				{"description", "Host, when target is a bare port"}})},
			{"timeout", Json::object({{"type", "integer"}, {"cli", "--timeout"}, {"placeholder", "s"},
				{"description", "Seconds per try (3, max 30)"}})},
			{"udp", Json::object({{"type", "boolean"}, {"cli", "--udp"},
				{"description", "UDP: send payload, show reply"}})},
			{"payload", Json::object({{"type", "string"}, {"cli", "--payload"}, {"placeholder", "text"},
				{"terse", true}, {"description", "udp: what to send"}})},
		})},
		{"okExits", Json::list({FT_OK, FT_NO_MATCH})},
		{"records", true},
	});
}

int reachCommand::run(const Strings& arguments) {
	const auto [flags, given] = argParser::parseSpec(spec(), arguments);
	if(given.empty()) fail("usage: ft reach [flags] <host:port | url>...");
	std::vector<networkTarget> targets;
	for(const std::string& target : given) targets.push_back(targetOf(target, flags));
	int timeout = DEFAULT_TIMEOUT;
	if(flags.has("--timeout")) {
		timeout = static_cast<int>(positiveNumber::from(flags.text("--timeout"), "--timeout", MAX_TIMEOUT));
	}
	const bool isUdp = flags.has("--udp");
	if(!isUdp && flags.has("--payload")) fail("payload is the datagram udp=true sends; a TCP connect sends nothing");
	std::vector<targetProbe> probes;
	for(const networkTarget& target : targets) {
		if(isUdp) {
			probes.push_back(udpProbe(target, flags.text("--payload", "\n"), timeout));
		} else {
			probes.push_back(tcpProbe(target, timeout));
		}
	}
	if(probes.size() == 1) return reportOne(probes[0]);
	return reportSeveral(probes);
}
