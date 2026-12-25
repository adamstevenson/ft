#include "argParser.h"
#include "commands.h"
#include "encoding.h"
#include "fail.h"
#include "ftReport.h"
#include "hostNames.h"
#include "networkTarget.h"
#include "process.h"
#include "programRun.h"
#include "regex.h"
#include "toolMentions.h"
#include "wording.h"

#include <algorithm>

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

		static digAnswer to(const Strings& question, const Strings& serverArguments);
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

	digAnswer digAnswer::to(const Strings& question, const Strings& serverArguments) {
		static const std::string STATUS = "~->>HEADER<<-.*status: (\\w+)~";
		static const std::string TIME = "~^;; Query time: (\\d+) msec~";
		static const std::string SERVER = "~^;; SERVER: ([^(\\s]+)~";
		static const std::string FAILURE = "~^;; (.*(?:timed out|error|could not|no servers).*)$~i";
		if(process::find("dig").empty()) fail("dig is not installed; ft dns needs it (dnsutils or bind-utils)");
		Strings command = {"dig", "+noall", "+comments", "+answer", "+stats", "+time=2", "+tries=1"};
		command.insert(command.end(), serverArguments.begin(), serverArguments.end());
		command.insert(command.end(), question.begin(), question.end());
		digAnswer answer;
		const programRun::captured run = programRun::capture(command);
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
		}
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
		const std::string name;
		const Strings types;
		// NOERROR when a question was answered so, else what the first got; '' when no server answered.
		std::string status;
		std::string server;
		long long milliseconds = 0;
		std::string failure;

		dnsLookup(const std::string& name, const Strings& types, const Strings& serverArguments);

		std::vector<dnsRecord> records(const std::string& type) const { return byType.get(type).values(); }
		// "2 A", "no MX", "SERVFAIL for TXT", "no answer for NS" or "SOA not asked".
		std::string outcome(const std::string& type) const;
		std::string outcomes() const;
		// Whether what is not there for these types is known not to be.
		bool answers(const Strings& asked) const;
		std::vector<dnsRecord> aliases() const { return aliasesByName.values(); }
		// The name at the end of the alias chain.
		std::string canonicalName() const;
		Strings addresses() const;
		bool asksAddresses() const { return text::isOneOf("A", types) || text::isOneOf("AAAA", types); }
		bool isEmpty() const { return byType.empty() && aliasesByName.empty(); }

	private:
		// The records of each type by their values.
		orderedMap<std::string, orderedMap<std::string, dnsRecord>> byType;
		// What each question asked got: NOERROR, SERVFAIL ..., '' for no answer.
		orderedMap<std::string, std::string> statuses;
		orderedMap<std::string, dnsRecord> aliasesByName;

		Strings question(const std::string& type) const;
		void take(const digAnswer& answer, const std::string& type);
	};

	// A first question that no server answers, or any that says the name does not exist, ends the lookup: the rest
	// would repeat it. A server that fails for one type may answer for the next.
	dnsLookup::dnsLookup(const std::string& name, const Strings& types, const Strings& serverArguments)
		: name(name), types(types) {
		for(const std::string& type : types) {
			const digAnswer answer = digAnswer::to(question(type), serverArguments);
			take(answer, type);
			if(status.empty() || answer.status == "NXDOMAIN") break;
		}
	}

	Strings dnsLookup::question(const std::string& type) const {
		if(type == "PTR" && networkTarget::isAddress(name)) return {"-x", name};
		// Without -q, dig takes a name such as -f/some/file for an option, and sends the lines of that file as
		// questions.
		return {"-q", name, "-t", type};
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
			[&](const std::string& type) { return !text::isOneOf(type, types) || statuses.get(type) == "NOERROR"; });
	}

	std::string dnsLookup::canonicalName() const {
		std::string last = name;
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
		std::string hostsWarning() const;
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
		if(!lookup.failure.empty()) return lookup.name + ": no DNS server answered (" + lookup.failure + ")";
		if(lookup.status == "NXDOMAIN") {
			return lookup.name + " does not exist in DNS (NXDOMAIN from " + answeredBy()
				+ ") and /etc/hosts does not map it, so nothing on this machine resolves it; a dev site with no DNS is"
				" reached by its IP plus a Host header" + toolMentions::advice(" (ft_http host=)");
		}
		if(lookup.status == "NOERROR" && !lookup.answers(lookup.types)) {
			return lookup.name + ": no records found: " + lookup.outcomes() + " (answered by " + answeredBy() + ")";
		}
		if(lookup.status == "NOERROR") {
			// A, AAAA or MX.
			std::string types = text::join(", ", Strings(lookup.types.begin(), lookup.types.end() - 1));
			if(!types.empty()) types += " or ";
			return lookup.name + " exists but has no " + types + lookup.types.back()
				+ " records (answered by " + answeredBy() + ")";
		}
		return lookup.name + ": " + answeredBy() + " answered " + lookup.status + ", with no records";
	}

	std::string dnsReport::summary() const {
		std::string text = lookup.name + ": ";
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
			ftReport::note(hostsWarning());
			return;
		}
		if(!lookup.asksAddresses() || !lookup.addresses().empty() || !lookup.answers(ADDRESS_TYPES)) return;
		ftReport::note(lookup.name + " has no address in DNS, so nothing reaches it by name without an"
			" /etc/hosts entry; a dev site is reached by its IP plus a Host header"
			+ toolMentions::advice(" (ft_http host=)"));
	}

	// /etc/hosts wins over DNS for every program here, and for nothing anywhere else.
	std::string dnsReport::hostsWarning() const {
		const std::string mapped = "/etc/hosts maps " + lookup.name + " to " + text::join(", ", hosts);
		const Strings dnsAddresses = lookup.addresses();
		const bool isSame = std::is_permutation(hosts.begin(), hosts.end(), dnsAddresses.begin(), dnsAddresses.end());
		if(lookup.asksAddresses() && isSame) return mapped + ", the same addresses DNS gives";
		std::string local = text::join(", ", systemResolver::lookup(lookup.name).addresses);
		if(local.empty()) local = "nothing";
		return "WARNING: " + mapped + ", so programs on this machine get " + local
			+ " (getent ahosts) while " + dnsSays(dnsAddresses)
			+ "; other machines, and dig, follow DNS";
	}

	std::string dnsReport::dnsSays(const Strings& addresses) const {
		if(!lookup.failure.empty()) return "no DNS server answered";
		if(!lookup.asksAddresses()) return "DNS was not asked for addresses";
		if(addresses.empty() && !lookup.answers(ADDRESS_TYPES)) return "DNS did not answer for its addresses";
		if(addresses.empty()) return "DNS has no address for it";
		return "DNS gives " + text::join(", ", addresses);
	}

	void dnsReport::writeRecords(const std::string& type) const {
		const std::vector<dnsRecord> records = lookup.records(type);
		const std::size_t count = records.size();
		for(std::size_t index = 0; index < std::min(count, MOST_PER_TYPE); index++) {
			const dnsRecord& record = records[index];
			const std::string shown = utf8Text::clipped(record.value, VALUE_CLIP);
			ftReport::row(rowText(type, shown, "ttl " + std::to_string(record.ttl)),
				rawValue(record) + "\t" + type + "\n");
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

	Strings serverArguments(const std::string& server) {
		if(server.empty()) return {};
		const networkTarget target = networkTarget::parse(server, "", DNS_PORT);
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
	const std::string name = text::trimRight(text::lower(text::trim(given[0])), ".");
	if(name.empty()) fail(USAGE);
	const std::string server = text::trim(flags.text("--server"));
	const Strings types = typesFor(flags, name);
	const dnsLookup lookup(name, types, serverArguments(server));
	std::string resolverNote;
	if(server.empty()) resolverNote = ", the nameserver in /etc/resolv.conf";
	Strings hosts;
	if(!networkTarget::isAddress(name)) hosts = hostsFile::addresses(name);
	return dnsReport(lookup, hosts, resolverNote).write();
}
