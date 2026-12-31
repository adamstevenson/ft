#include "argParser.h"
#include "commands.h"
#include "encoding.h"
#include "fail.h"
#include "ftReport.h"
#include "hostNames.h"
#include "networkTarget.h"
#include "process.h"
#include "programRun.h"
#include "punycode.h"
#include "regex.h"
#include "toolMentions.h"
#include "wording.h"

#include <algorithm>
#include <set>

namespace {
	constexpr int DNS_PORT = 53;
	const std::string USAGE = "usage: ft dns [flags] <name>";
	const Strings DEFAULT_TYPES = {"A", "AAAA", "MX", "TXT", "NS"};
	const Strings ADDRESS_TYPES = {"A", "AAAA"};
	const Strings KNOWN_TYPES = {"A", "AAAA", "CNAME", "MX", "TXT", "NS", "SOA", "SRV", "CAA", "PTR"};

	class dnsCommand : public ftCommand {
	public:
		std::string name() const override;
		std::string summary() const override;
		std::string helpText() const override;
		Json spec() const override;
		int run(const Strings& arguments) override;
	};

	// A name as it was given and as DNS has it, which is in ASCII alone.
	struct dnsName {
		std::string given;
		std::string asked;

		static dnsName of(const std::string& text);
		// "münchen.de (xn--mnchen-3ya.de)", or the name alone when the two are the same.
		std::string shown() const;
	};

	dnsName dnsName::of(const std::string& text) {
		const std::string given = text::trimRight(text::lower(text::trim(text)), ".");
		std::string asked = given;
		if(!encoding::isAscii(given)) {
			asked = text::trimRight(punycode::encoded(given).value_or(given), ".");
			if(!encoding::isAscii(asked)) {
				fail("'" + given + "' has no form that DNS takes: a name is UTF-8 text with no capital letter outside ASCII"
					" and no part over 63 bytes");
			}
		}
		if(asked.empty()) fail(USAGE);
		return {given, asked};
	}

	std::string dnsName::shown() const {
		if(given == asked) return given;
		return given + " (" + asked + ")";
	}

	struct dnsRecord {
		std::string name;
		long long ttl = 0;
		std::string type;
		std::string value;
	};

	// One dig question, read from dig's own report.
	struct digAnswer {
		// '' when no server answered, and failure then says why.
		std::string status;
		std::string server;
		long long milliseconds = 0;
		std::vector<dnsRecord> records;
		std::string failure;
		// No server answered, and one let the time pass.
		bool timedOut = false;

		static digAnswer readFrom(const programRun::captured& run);
	};

	// The dig of this machine, kept from the user's .digrc, which may change the form of its report.
	class digProgram {
	public:
		explicit digProgram(const Strings& serverArguments) : serverArguments(serverArguments) {}

		digAnswer ask(const Strings& question, int seconds, int tries);

	private:
		Strings serverArguments;
		// An older dig refuses -r, and is told each setting of the form instead.
		Strings formArguments = {"-r"};

		programRun::captured run(const Strings& question, int seconds, int tries) const;
	};

	// A name's trailing dot is dropped from every value but TXT text, where a dot is content, and the root itself, as
	// in the null MX "0 ." of a domain that takes no mail.
	dnsRecord recordOf(const std::string& line) {
		static const std::string SPACES = "~\\s+~";
		Strings fields = regex::split(SPACES, text::trim(line), 5);
		fields.resize(5);
		std::string value = fields[4];
		if(fields[3] != "TXT" && !text::endsWith(" " + value, " .")) value = text::trimRight(value, ".");
		return {text::trimRight(fields[0], "."), text::toInteger(fields[1]), fields[3], value};
	}

	digAnswer digProgram::ask(const Strings& question, int seconds, int tries) {
		static const std::string REFUSED = "~^Invalid option: -r~m";
		if(process::find("dig").empty()) fail("dig is not installed; ft dns needs it (dnsutils or bind-utils)");
		programRun::captured answered = run(question, seconds, tries);
		if(formArguments.size() == 1 && regex::matches(REFUSED, answered.errors)) {
			formArguments = {"+noshort", "+ttlid", "+class", "+nottlunits", "+nomultiline"};
			answered = run(question, seconds, tries);
		}
		return digAnswer::readFrom(answered);
	}

	// dig heeds -r only as its first argument.
	programRun::captured digProgram::run(const Strings& question, int seconds, int tries) const {
		Strings command = {"dig"};
		command.insert(command.end(), formArguments.begin(), formArguments.end());
		for(const char* argument : {"+noall", "+comments", "+answer", "+stats"}) command.push_back(argument);
		command.push_back("+time=" + std::to_string(seconds));
		command.push_back("+tries=" + std::to_string(tries));
		command.insert(command.end(), serverArguments.begin(), serverArguments.end());
		command.insert(command.end(), question.begin(), question.end());
		return programRun::capture(command);
	}

	digAnswer digAnswer::readFrom(const programRun::captured& run) {
		static const std::string STATUS = "~->>HEADER<<-.*status: (\\w+)~";
		static const std::string TIME = "~^;; Query time: (\\d+) msec~";
		static const std::string SERVER = "~^;; SERVER: ([^(\\s]+)~";
		static const std::string FAILURE = "~^;; (.*(?:timed out|error|could not|no servers).*)$~i";
		digAnswer answer;
		bool hasWaited = false;
		for(const std::string& line : text::split("\n", run.output)) {
			if(!text::startsWith(line, ";")) {
				if(!line.empty()) answer.records.push_back(recordOf(line));
				continue;
			}
			const std::optional<regex::match> status = regex::first(STATUS, line);
			if(status) answer.status = (*status)[1];
			const std::optional<regex::match> time = regex::first(TIME, line);
			if(time) answer.milliseconds = text::toInteger((*time)[1]);
			const std::optional<regex::match> server = regex::first(SERVER, line);
			if(server) answer.server = (*server)[1];
			const std::optional<regex::match> failure = regex::first(FAILURE, line);
			if(failure && answer.failure.empty()) answer.failure = (*failure)[1];
			if(failure && text::contains(line, "timed out")) hasWaited = true;
		}
		answer.timedOut = hasWaited && answer.status.empty();
		// dig reports what stopped it before it asked, such as a server name that does not resolve, as an error.
		if(answer.status.empty() && answer.failure.empty()) {
			answer.failure = text::replace("dig: ", "", text::split("\n", text::trim(run.errors))[0]);
		}
		if(answer.status.empty() && answer.failure.empty()) answer.failure = "dig printed no answer";
		return answer;
	}

	// What dig gets for one name, asked one record type at a time.
	class dnsLookup {
	public:
		const dnsName name;
		const Strings types;
		// NOERROR when a question was answered so, else what the first got; '' when no server answered.
		std::string status;
		std::string server;
		long long milliseconds = 0;
		std::string failure;

		dnsLookup(const dnsName& name, const Strings& types, const Strings& serverArguments);

		std::vector<dnsRecord> records(const std::string& type) const { return byType.get(type).values(); }
		// "2 A", "no MX", "SERVFAIL for TXT", "no answer for NS" or "SOA not asked".
		std::string outcome(const std::string& type) const;
		std::string outcomes() const;
		// Whether what is not there for these types is known not to be: each was asked and answered, or there is no such
		// name.
		bool answers(const Strings& asked) const;
		std::vector<dnsRecord> aliases() const { return aliasesByName.values(); }
		// The name at the end of the alias chain.
		std::string canonicalName() const;
		Strings addresses() const;
		// Those of A and AAAA that were to be asked.
		Strings addressTypes() const;
		bool isEmpty() const { return byType.empty() && aliasesByName.empty(); }

	private:
		static constexpr int WAIT_SECONDS = 2;
		static constexpr int LONGER_WAIT_SECONDS = 4;

		// The records of each type by their values.
		orderedMap<std::string, orderedMap<std::string, dnsRecord>> byType;
		// What each question asked got: NOERROR, SERVFAIL ..., '' for no answer.
		orderedMap<std::string, std::string> statuses;
		orderedMap<std::string, dnsRecord> aliasesByName;

		Strings question(const std::string& type) const;
		digAnswer answerFor(const std::string& type, digProgram& dig) const;
		void take(const digAnswer& answer, const std::string& type);
	};

	// A first question that no server answers, or any that says the name does not exist, ends the lookup: the rest
	// would repeat it. A server that fails for one type may answer for the next.
	dnsLookup::dnsLookup(const dnsName& name, const Strings& types, const Strings& serverArguments)
		: name(name), types(types) {
		digProgram dig(serverArguments);
		for(const std::string& type : types) {
			const digAnswer answer = answerFor(type, dig);
			take(answer, type);
			if(status.empty() || answer.status == "NXDOMAIN") break;
		}
	}

	// One lost datagram is no silent server: the first question is asked once more when it timed out, with a longer wait,
	// and dig repeats a later one itself, as the server is known to answer by then.
	digAnswer dnsLookup::answerFor(const std::string& type, digProgram& dig) const {
		if(!statuses.empty()) return dig.ask(question(type), WAIT_SECONDS, 2);
		const digAnswer answer = dig.ask(question(type), WAIT_SECONDS, 1);
		if(!answer.timedOut) return answer;
		return dig.ask(question(type), LONGER_WAIT_SECONDS, 1);
	}

	Strings dnsLookup::question(const std::string& type) const {
		if(type == "PTR" && networkTarget::isAddress(name.asked)) return {"-x", name.asked};
		// Without -q, dig takes a name such as -f/some/file for an option, and sends the lines of that file as
		// questions.
		return {"-q", name.asked, "-t", type};
	}

	// A CNAME answering a question for another type is a link of the name's alias chain.
	void dnsLookup::take(const digAnswer& answer, const std::string& type) {
		if(statuses.empty() || answer.status == "NOERROR") status = answer.status;
		if(status.empty()) failure = answer.failure;
		statuses[type] = answer.status;
		if(server.empty()) server = answer.server;
		milliseconds += answer.milliseconds;
		for(const dnsRecord& record : answer.records) {
			if(record.type == type) {
				byType[type][record.value] = record;
			} else if(record.type == "CNAME") {
				aliasesByName[record.name] = record;
			}
		}
	}

	std::string dnsLookup::outcome(const std::string& type) const {
		const std::string* said = statuses.find(type);
		if(said == nullptr) return type + " not asked";
		if(said->empty()) return "no answer for " + type;
		if(*said != "NOERROR") return *said + " for " + type;
		const std::size_t found = records(type).size();
		if(found == 0) return "no " + type;
		return std::to_string(found) + " " + type;
	}

	std::string dnsLookup::outcomes() const {
		Strings said;
		for(const std::string& type : types) said.push_back(outcome(type));
		return text::join(", ", said);
	}

	bool dnsLookup::answers(const Strings& asked) const {
		if(status == "NXDOMAIN") return true;
		return std::all_of(asked.begin(), asked.end(),
			[&](const std::string& type) { return statuses.get(type) == "NOERROR"; });
	}

	Strings dnsLookup::addressTypes() const {
		Strings asked;
		for(const std::string& type : ADDRESS_TYPES) {
			if(text::isOneOf(type, types)) asked.push_back(type);
		}
		return asked;
	}

	std::string dnsLookup::canonicalName() const {
		std::string last = name.asked;
		const std::size_t links = aliasesByName.size();
		for(std::size_t step = 0; step < links && aliasesByName.has(last); step++) last = aliasesByName.get(last).value;
		return last;
	}

	Strings dnsLookup::addresses() const {
		Strings addresses = byType.get("A").keys();
		const Strings longer = byType.get("AAAA").keys();
		addresses.insert(addresses.end(), longer.begin(), longer.end());
		return addresses;
	}

	// Writes what a dnsLookup found, and what /etc/hosts does to the name on this machine.
	class dnsReport {
	public:
		// The note follows the answering server's name: where ft found it, or '' for a server given.
		dnsReport(const dnsLookup& lookup, const Strings& hosts, const std::string& resolverNote)
			: lookup(lookup), hosts(hosts), resolverNote(resolverNote) {}

		// The exit: 0, or 2 for a name that does not resolve.
		int write() const;

	private:
		static constexpr std::size_t VALUE_WIDTH = 40;
		static constexpr std::size_t MOST_PER_TYPE = 20;
		static constexpr std::size_t VALUE_CLIP = 200;

		const dnsLookup& lookup;
		Strings hosts;
		std::string resolverNote;

		std::string answeredBy() const { return lookup.server + resolverNote; }
		std::string unresolvedSentence() const;
		std::string summary() const;
		// What a server said in place of records: "not in DNS (NXDOMAIN from ...)", and of an alias where it leads.
		std::string refusal() const;
		void writeAddressNote() const;
		std::string hostsNote() const;
		// "A" or "AAAA" when only that one was asked for, else ''.
		std::string onlyFamily() const;
		// The addresses /etc/hosts has of the families asked for.
		Strings comparedHosts() const;
		std::string dnsSays(const Strings& addresses) const;
		void writeRecords(const std::string& type) const;
		static std::string rowText(const std::string& type, const std::string& value, const std::string& after);
		static std::string rawValue(const dnsRecord& record);
	};

	int dnsReport::write() const {
		const bool hasAnswer = lookup.failure.empty() && !lookup.isEmpty();
		if(hosts.empty() && !hasAnswer) return ftReport::noResult(unresolvedSentence());
		ftReport::verdict(summary());
		writeAddressNote();
		for(const dnsRecord& alias : lookup.aliases()) {
			ftReport::row(rowText("CNAME", alias.name + " → " + alias.value, "ttl " + std::to_string(alias.ttl)),
				alias.value + "\tCNAME\n");
		}
		for(const std::string& type : lookup.types) writeRecords(type);
		for(const std::string& address : hosts) {
			ftReport::row(rowText("hosts", address, "/etc/hosts"), address + "\thosts\n");
		}
		if(hosts.empty() && lookup.status != "NOERROR") return FT_NO_MATCH;
		return FT_OK;
	}

	std::string dnsReport::unresolvedSentence() const {
		const std::string name = lookup.name.shown();
		if(!lookup.failure.empty()) return name + ": no DNS server answered (" + lookup.failure + ")";
		if(lookup.status == "NXDOMAIN") {
			return name + " does not exist in DNS (NXDOMAIN from " + answeredBy()
				+ ") and /etc/hosts does not map it, so nothing on this machine resolves it; a dev site with no DNS is"
				" reached by its IP plus a Host header" + toolMentions::advice(" (ft_http host=)");
		}
		if(lookup.status == "NOERROR" && !lookup.answers(lookup.types)) {
			return name + ": no records found: " + lookup.outcomes() + " (answered by " + answeredBy() + ")";
		}
		if(lookup.status == "NOERROR") {
			// A, AAAA or MX.
			std::string types = text::join(", ", Strings(lookup.types.begin(), lookup.types.end() - 1));
			if(!types.empty()) types += " or ";
			return name + " exists but has no " + types + lookup.types.back()
				+ " records (answered by " + answeredBy() + ")";
		}
		return name + ": " + answeredBy() + " answered " + lookup.status + ", with no records";
	}

	std::string dnsReport::summary() const {
		std::string text = lookup.name.shown() + ": ";
		if(!lookup.failure.empty()) return text + "no DNS server answered (" + lookup.failure + "); /etc/hosts maps it";
		if(lookup.status != "NOERROR") {
			text += refusal();
			if(!hosts.empty()) text += "; /etc/hosts maps it";
			return text;
		}
		if(!lookup.aliases().empty()) text += "an alias of " + lookup.canonicalName() + "; ";
		text += lookup.outcomes() + "; answered by " + answeredBy();
		if(!resolverNote.empty()) text += ",";
		return text + " in " + std::to_string(lookup.milliseconds) + " ms";
	}

	std::string dnsReport::refusal() const {
		const std::string answer = " (" + lookup.status + " from " + answeredBy() + ")";
		if(lookup.aliases().empty()) return "not in DNS" + answer;
		const std::string alias = "an alias of " + lookup.canonicalName();
		if(lookup.status == "NXDOMAIN") return alias + ", which does not exist in DNS" + answer;
		return alias + ", for which DNS gives no records" + answer;
	}

	// What a name with no address of its own in DNS means on this machine: /etc/hosts decides, or nothing reaches it
	// by name.
	void dnsReport::writeAddressNote() const {
		if(!hosts.empty()) {
			ftReport::note(hostsNote());
			return;
		}
		if(lookup.addressTypes().empty() || !lookup.addresses().empty() || !lookup.answers(ADDRESS_TYPES)) return;
		ftReport::note(lookup.name.shown() + " has no address in DNS, so nothing reaches it by name without an"
			" /etc/hosts entry; a dev site is reached by its IP plus a Host header"
			+ toolMentions::advice(" (ft_http host=)"));
	}

	std::string dnsReport::onlyFamily() const {
		const Strings asked = lookup.addressTypes();
		if(asked.size() != 1) return "";
		return asked[0];
	}

	Strings dnsReport::comparedHosts() const {
		const std::string family = onlyFamily();
		if(family.empty()) return hosts;
		Strings compared;
		for(const std::string& address : hosts) {
			if(text::contains(address, ":") == (family == "AAAA")) compared.push_back(address);
		}
		return compared;
	}

	// The addresses by their bytes, as ::1 may be written 0:0:0:0:0:0:0:1 too; what is no address stays as it is.
	std::set<std::string> distinctAddresses(const Strings& addresses) {
		std::set<std::string> distinct;
		for(const std::string& address : addresses) {
			const std::string bytes = networkTarget::addressBytes(address);
			if(bytes.empty()) {
				distinct.insert(address);
			} else {
				distinct.insert(bytes);
			}
		}
		return distinct;
	}

	// /etc/hosts wins over DNS for every program here, and for nothing anywhere else.
	std::string dnsReport::hostsNote() const {
		const std::string mapped = "/etc/hosts maps " + lookup.name.shown() + " to " + text::join(", ", hosts);
		const Strings dnsAddresses = lookup.addresses();
		const Strings asked = lookup.addressTypes();
		const std::string family = onlyFamily();
		const std::set<std::string> here = distinctAddresses(comparedHosts());
		if(!asked.empty() && here == distinctAddresses(dnsAddresses)) {
			if(family.empty()) return mapped + ", the same addresses DNS gives";
			if(!here.empty()) return mapped + ", with the same " + family + " addresses DNS gives";
			if(lookup.status == "NOERROR" && lookup.answers(asked)) {
				return mapped + "; neither it nor DNS has an " + family + " address for the name";
			}
		}
		std::string local = text::join(", ", systemResolver::lookup(lookup.name.asked).addresses);
		if(local.empty()) local = "nothing";
		return "WARNING: " + mapped + ", so programs on this machine get " + local
			+ " (getent ahosts) while " + dnsSays(dnsAddresses)
			+ "; other machines, and dig, follow DNS";
	}

	std::string dnsReport::dnsSays(const Strings& addresses) const {
		if(!lookup.failure.empty()) return "no DNS server answered";
		const Strings asked = lookup.addressTypes();
		if(asked.empty()) return "DNS was not asked for addresses";
		// "AAAA " before what is said of that family alone.
		std::string family = onlyFamily();
		if(!family.empty()) family += " ";
		if(!addresses.empty()) return "DNS gives " + family + text::join(", ", addresses);
		if(!lookup.answers(asked)) return "DNS did not answer for its " + family + "addresses";
		if(lookup.status == "NXDOMAIN") return "DNS has no address for it";
		return "DNS has no " + family + "address for it";
	}

	// The data has every record. A value is cut among those of other types only: who asks for one type reads it whole.
	void dnsReport::writeRecords(const std::string& type) const {
		const std::vector<dnsRecord> records = lookup.records(type);
		const std::size_t count = records.size();
		std::size_t cut = 0;
		for(std::size_t index = 0; index < count; index++) {
			const dnsRecord& record = records[index];
			const std::string data = rawValue(record) + "\t" + type + "\n";
			if(index >= MOST_PER_TYPE) {
				ftReport::row("", data);
				continue;
			}
			std::string shown = record.value;
			if(lookup.types.size() > 1) shown = utf8Text::clipped(shown, VALUE_CLIP);
			if(shown != record.value) cut++;
			ftReport::row(rowText(type, shown, "ttl " + std::to_string(record.ttl)), data);
		}
		if(cut == 1) ftReport::note("1 " + type + " value cut; type=" + type + " shows it whole");
		if(cut > 1) {
			ftReport::note(std::to_string(cut) + " " + type + " values cut; type=" + type + " shows them whole");
		}
		if(count > MOST_PER_TYPE) {
			ftReport::note(std::to_string(count - MOST_PER_TYPE) + " more " + type + " records not shown");
		}
	}

	// The value is padded by its characters: an arrow is one in three bytes.
	std::string dnsReport::rowText(const std::string& type, const std::string& value, const std::string& after) {
		const std::size_t width = VALUE_WIDTH + value.size() - encoding::length(value);
		return text::padRight(type, 6) + " " + text::padRight(value, width) + " " + after + "\n";
	}

	// The byte that dig writes as \" or as \195, a decimal number. A control character stays escaped, as it would break
	// up the row.
	std::string escapedByte(const regex::match& escape) {
		if(escape[1].size() == 1) return escape[1];
		const long long byte = text::toInteger(escape[1]);
		if(byte < ' ' || byte == 0x7F) return escape[0];
		return std::string(1, static_cast<char>(byte));
	}

	// TXT text as its strings joined, without dig's quotes, and without its escapes when that leaves UTF-8, as data
	// must be.
	std::string dnsReport::rawValue(const dnsRecord& record) {
		static const std::string QUOTED = "~\"((?:[^\"\\\\]|\\\\.)*)\"~";
		static const std::string ESCAPE = "~\\\\([0-9]{3}|.)~";
		if(record.type != "TXT" || !regex::matches(QUOTED, record.value)) return record.value;
		std::string joined;
		for(const regex::match& quoted : regex::all(QUOTED, record.value)) joined += quoted[1];
		const std::string text = regex::replaceEach(ESCAPE, escapedByte, joined);
		if(!encoding::isUtf8(text)) return joined;
		return text;
	}

	Strings typesFor(const flagValues& flags, const std::string& name) {
		if(networkTarget::isAddress(name)) return {"PTR"};
		if(!flags.has("--type")) return DEFAULT_TYPES;
		const std::string type = text::upper(text::trim(flags.text("--type")));
		if(text::isOneOf(type, KNOWN_TYPES)) return {type};
		fail("unknown record type '" + flags.text("--type") + "'; ft dns asks for " + text::join(", ", KNOWN_TYPES));
	}

	// The server may be given as dig and the answers here write it too: 10.0.0.2#53, ::1#53.
	Strings serverArguments(const std::string& server) {
		static const std::string PLACE_OF_DIG = "~^\\[?([^#\\[\\]/\\s]+)\\]?#(.+)$~";
		if(server.empty()) return {};
		std::string place = server;
		const std::optional<regex::match> written = regex::first(PLACE_OF_DIG, server);
		if(written) place = networkTarget::endpoint((*written)[1], (*written)[2]);
		const networkTarget target = networkTarget::parse(place, "", DNS_PORT);
		return {"@" + target.host, "-p", std::to_string(target.port)};
	}
}

commands::Made commands::dns() {
	return std::make_unique<dnsCommand>();
}

std::string dnsCommand::name() const {
	return "dns";
}

std::string dnsCommand::summary() const {
	return "every DNS record for a name, which server answered, and where /etc/hosts overrides DNS";
}

std::string dnsCommand::helpText() const {
	return USAGE + "\n\n"
		"Asks dig for the A, AAAA, MX, TXT and NS records of a name (an address gets its PTR), follows\n"
		"a CNAME chain and names the server that answered. When /etc/hosts maps the name, it says what\n"
		"programs on this machine get (getent ahosts) against what DNS gives, since the two then reach\n"
		"different machines. A name nothing resolves is one sentence and exit 2; an alias of such a name\n"
		"is shown too.\n\n"
		+ argParser::optionsHelp(spec());
}

Json dnsCommand::spec() const {
	return Json::object({
		{"tool", "dns"},
		{"base", false},
		{"input", nullptr},
		{"data", "value, record type"},
		{"examples", Json::list({
			Json::object({{"args", Json::list({"--server", "{dns}", "ft.test"})},
				{"needs", "dnsServer"}, {"expect", "result"}}),
			Json::object({{"args", Json::list({"--server", "{dns}", "missing.ft.test"})},
				{"needs", "dnsServer"}, {"expect", "noResult"}}),
		})},
		{"description", "DNS records for a name (dig, host): A, AAAA, CNAME chain, MX, TXT, NS, "
			"PTR for an IP, the answering server, and a warning when /etc/hosts maps the name differently. "
			"Nothing resolves: exit 2."},
		{"params", Json::object({
			{"name", Json::object({{"type", "string"}, {"cli", "positional"}, {"required", true},
				{"description", "Host name, or an IP for its PTR"}})},
			{"type", Json::object({{"type", "string"}, {"cli", "--type"}, {"placeholder", "type"}, {"bare", true},
				{"description", "One record type alone (MX, TXT, SRV, CAA, SOA...)"}})},
			{"server", Json::object({{"type", "string"}, {"cli", "--server"}, {"placeholder", "host[:port]"},
				{"description", "DNS server to ask in place of /etc/resolv.conf's"}})},
		})},
		{"okExits", Json::list({FT_OK, FT_NO_MATCH})},
		{"records", true},
	});
}

int dnsCommand::run(const Strings& arguments) {
	const auto [flags, given] = argParser::parseSpec(spec(), arguments);
	if(given.size() != 1) fail(USAGE);
	const dnsName name = dnsName::of(given[0]);
	const std::string server = text::trim(flags.text("--server"));
	const Strings types = typesFor(flags, name.asked);
	const dnsLookup lookup(name, types, serverArguments(server));
	std::string resolverNote;
	if(server.empty()) resolverNote = ", the nameserver in /etc/resolv.conf";
	Strings hosts;
	if(!networkTarget::isAddress(name.asked)) hosts = hostsFile::addresses(name.asked);
	return dnsReport(lookup, hosts, resolverNote).write();
}
