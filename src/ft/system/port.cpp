#include "argParser.h"
#include "commands.h"
#include "fail.h"
#include "ftReport.h"
#include "portHolders.h"
#include "processContext.h"
#include "toolMentions.h"
#include "wording.h"

#include <algorithm>
#include <array>
#include <arpa/inet.h>
#include <netdb.h>
#include <optional>

namespace {
	struct connection {
		// This machine's end of it, of a server's port.
		netSocket end;
		// None when they are not visible.
		Pids holders;
	};

	// The established ones on one port.
	using Connections = std::vector<connection>;

	// By port; empty when connections were not asked for.
	using PortConnections = std::unordered_map<long long, Connections>;

	bool takesConnectionsTo(const std::string& listening, const std::string& address) {
		return listening == address || listening == "0.0.0.0" || listening == "::";
	}

	// Whether the socket is the end of a connection that a server accepted. A program may have the port of a server for
	// its own end of another connection, on another address. Of a port with no server left, every connection counts.
	bool isAccepted(const netSocket& socket, const Sockets& listeners) {
		bool hasServer = false;
		for(const netSocket& listener : listeners) {
			if(listener.port != socket.port) continue;
			const bool isSameProtocol = listener.protocol == socket.protocol;
			if(isSameProtocol && takesConnectionsTo(listener.address, socket.address)) return true;
			hasServer = true;
		}
		return !hasServer;
	}

	PortConnections connectionsOn(const std::vector<long long>& ports) {
		PortConnections connections;
		for(const long long port : ports) connections[port] = {};
		const Sockets listeners = socketTable::listening(socketTable::TCP);
		Sockets sockets = socketTable::established();
		std::erase_if(sockets, [&](const netSocket& socket) {
			return !connections.contains(socket.port) || !isAccepted(socket, listeners);
		});
		const SocketOwners owners = socketTable::owners(sockets);
		for(const netSocket& socket : sockets) {
			const auto holders = owners.find(socket.inode);
			if(holders == owners.end()) {
				connections[socket.port].push_back({socket, {}});
			} else {
				connections[socket.port].push_back({socket, holders->second});
			}
		}
		return connections;
	}

	// Whether the connection came to the row's address and one of the row's processes holds it, so that a forked
	// worker's count for the server it belongs to. For a row whose owner is not visible, its holder is not either.
	bool couldTake(const portHolders::row& row, const connection& made) {
		if(row.protocol != made.end.protocol || !takesConnectionsTo(row.address, made.end.address)) return false;
		if(row.pid == 0) return made.holders.empty();
		return shareAPid(made.holders, row.holders);
	}

	bool hasExactTaker(const std::vector<portHolders::row>& rows, const connection& made) {
		return std::any_of(rows.begin(), rows.end(), [&made](const portHolders::row& row) {
			return row.address == made.end.address && couldTake(row, made);
		});
	}

	// How many connections a row of a port took, "-" for UDP, which has none. Of two rows that could take one, the
	// kernel gives it to that with the exact address.
	std::string takenBy(const portHolders::row& row, const std::vector<portHolders::row>& rows,
		const Connections& connections) {
		if(!text::isOneOf(row.protocol, socketTable::TCP)) return "-";
		return std::to_string(std::count_if(connections.begin(), connections.end(), [&](const connection& made) {
			if(!couldTake(row, made)) return false;
			return row.address == made.end.address || !hasExactTaker(rows, made);
		}));
	}

	// "1 established connection", or with several holders "12 established connections (pid 1234: 7, pid 5678: 5)",
	// which shows how SO_REUSEPORT is sharing them out.
	std::string connectionText(const Connections& connections) {
		const std::string text = quantity::of(connections.size(), "established connection",
			"established connections");
		orderedMap<long long, long long> byPid;
		for(const connection& made : connections) {
			for(const long long pid : made.holders) byPid[pid]++;
		}
		if(byPid.size() < 2) return text;
		Strings shares;
		for(const auto& [pid, held] : byPid) {
			shares.push_back("pid " + std::to_string(pid) + ": " + std::to_string(held));
		}
		return text + " (" + text::join(", ", shares) + ")";
	}

	// "; /etc/services names it http-alt", or '' for a port it does not name.
	std::string serviceWords(long long port, const std::string& protocol) {
		std::string family = "tcp";
		if(text::startsWith(protocol, "udp")) family = "udp";
		const struct servent* service = ::getservbyport(htons(static_cast<std::uint16_t>(port)), family.c_str());
		if(service == nullptr) return "";
		return std::string("; /etc/services names it ") + service->s_name;
	}

	// "; pid 1234 up 2h05m in /srv/app" for each holder visible to this user: which server answered, and whether
	// it is the one just started.
	std::string holderContext(const std::vector<portHolders::row>& rows) {
		std::string text;
		Pids told;
		for(const portHolders::row& row : rows) {
			if(row.pid == 0 || holdsPid(told, row.pid)) continue;
			told.push_back(row.pid);
			const std::optional<runningProcess> process = procTable::withoutCommand(row.pid);
			if(process) text += "; pid " + std::to_string(row.pid) + " " + processContext::of(row.pid, process->started);
		}
		return text;
	}

	// After "nothing listening": ft_port sees only this machine's listening sockets, so a connection test, to this
	// machine or another, is ft_reach's.
	std::string reachHint(const std::vector<long long>& ports) {
		Strings targets;
		for(const long long port : ports) targets.push_back("\"127.0.0.1:" + std::to_string(port) + "\"");
		if(targets.size() == 1) {
			return toolMentions::advice("; ft_reach target=" + targets[0]
				+ " tests a connection (another host: its address)");
		}
		return toolMentions::advice("; ft_reach targets=[" + text::join(",", targets)
			+ "] tests connections (another host: its address)");
	}

	std::string pidText(const portHolders::row& row) {
		if(row.pid == 0) return "-";
		return std::to_string(row.pid);
	}

	// What a pipe step reads of a row: protocol, address:port, pid (- when its owner is not visible) and the whole
	// command line, tab-separated.
	std::string dataRow(const portHolders::row& row) {
		return row.protocol + "\t" + row.endpoint + "\t" + pidText(row) + "\t" + row.commandLine + "\n";
	}

	void keepData(const std::vector<portHolders::row>& rows) {
		for(const portHolders::row& row : rows) ftReport::row("", dataRow(row));
	}

	// "port 9001: listening on 0.0.0.0 (tcp), pid 1234 ./server; pid 1234 up 2h05m in /srv/app", or "port 9001:
	// nothing listening", each with its /etc/services name.
	std::string portSentence(long long port, const portHolders& holders, const std::vector<portHolders::row>& rows,
		const PortConnections& connections) {
		std::string sentence = holders.verdict();
		const auto made = connections.find(port);
		if(made != connections.end()) sentence += ", " + connectionText(made->second);
		if(rows.empty()) return sentence + serviceWords(port, "tcp");
		return sentence + holderContext(rows) + serviceWords(port, rows[0].protocol);
	}

	int answerPort(long long port, const PortConnections& connections) {
		const portHolders holders = portHolders::onPort(port, socketTable::PROTOCOLS);
		const std::vector<portHolders::row> rows = holders.rows();
		const std::string sentence = portSentence(port, holders, rows, connections);
		if(!holders.isHeld()) return ftReport::noResult(sentence + reachHint({port}));
		ftReport::verdict(sentence);
		keepData(rows);
		return FT_OK;
	}

	// "2 ports: 9001 listening, 9002 nothing listening", then each port's sentence with its holders' data.
	int answerPorts(const std::vector<long long>& ports, const PortConnections& connections) {
		const std::vector<portHolders> answers = portHolders::onPorts(ports, socketTable::PROTOCOLS);
		Strings states;
		Strings named;
		bool anyHeld = false;
		for(std::size_t index = 0; index < ports.size(); index++) {
			named.push_back(std::to_string(ports[index]));
			if(answers[index].isHeld()) {
				anyHeld = true;
				states.push_back(named.back() + " listening");
			} else {
				states.push_back(named.back() + " nothing listening");
			}
		}
		if(!anyHeld) {
			return ftReport::noResult("nothing listening on any of " + std::to_string(ports.size())
				+ " ports: " + text::join(", ", named) + reachHint(ports));
		}
		ftReport::verdict(std::to_string(ports.size()) + " ports: " + text::join(", ", states));
		for(std::size_t index = 0; index < answers.size(); index++) {
			const std::vector<portHolders::row> rows = answers[index].rows();
			ftReport::label(portSentence(ports[index], answers[index], rows, connections) + "\n");
			keepData(rows);
		}
		return FT_OK;
	}

	const std::array<std::string, 6> HEADINGS = {"PROTO", "ADDRESS", "PID", "SOCKETS", "CONNECTIONS", "COMMAND"};

	// The columns stand in the order of the headings. The connections are '' when they were not asked for.
	std::string listedRow(const std::array<std::string, 6>& columns) {
		std::string row = text::format("%-5s  %-24s  %7s  %7s  ", columns[0].c_str(), columns[1].c_str(),
			columns[2].c_str(), columns[3].c_str());
		if(!columns[4].empty()) row += text::format("%11s  ", columns[4].c_str());
		return row + columns[5] + "\n";
	}

	// Every listening port, with a column of connections when they were asked for.
	int listPorts(const std::map<long long, portHolders>& every, const PortConnections& connections) {
		if(every.empty()) return ftReport::noResult("nothing is listening");
		std::size_t sockets = 0;
		for(const auto& [port, holders] : every) sockets += holders.socketCount();
		ftReport::verdict(quantity::of(sockets, "listening socket", "listening sockets") + " on "
			+ quantity::of(every.size(), "port", "ports"));
		std::array<std::string, 6> headings = HEADINGS;
		if(connections.empty()) headings[4] = "";
		ftReport::label(listedRow(headings));
		for(const auto& [port, holders] : every) {
			const std::vector<portHolders::row> rows = holders.rows();
			for(const portHolders::row& row : rows) {
				std::string taken;
				if(!connections.empty()) taken = takenBy(row, rows, connections.at(port));
				ftReport::row(listedRow({row.protocol, row.endpoint, pidText(row), std::to_string(row.sockets), taken,
					row.command}), dataRow(row));
			}
			if(!holders.problem().empty()) ftReport::note(holders.problem());
		}
		return FT_OK;
	}

	// No port is empty or 0: a call that gives one names none.
	bool namesNone(const std::string& port) {
		return port.empty() || port == "0";
	}

	// The ports given by --port and as arguments, each once, in the order given.
	std::vector<long long> askedPorts(const parsedArguments& parsed) {
		std::vector<long long> ports;
		const std::string single = parsed.flags.text("--port");
		if(!namesNone(single)) ports.push_back(positiveNumber::from(single, "--port", socketTable::HIGHEST_PORT));
		for(const std::string& given : parsed.positional) {
			if(namesNone(given)) continue;
			const long long port = positiveNumber::from(given, "port", socketTable::HIGHEST_PORT);
			if(std::find(ports.begin(), ports.end(), port) == ports.end()) ports.push_back(port);
		}
		return ports;
	}

	class portCommand : public ftCommand {
	public:
		std::string name() const override;
		std::string summary() const override;
		std::string helpText() const override;
		Json spec() const override;
		int run(const Strings& arguments) override;
	};
}

commands::Made commands::port() {
	return std::make_unique<portCommand>();
}

std::string portCommand::name() const {
	return "port";
}

std::string portCommand::summary() const {
	return "who is listening: each listening socket with its address, pid and command";
}

std::string portCommand::helpText() const {
	return "usage: ft port [--port <n>] [--connections] [<port>...]\n\n"
		"Lists every listening TCP socket (v4 and v6) and bound UDP socket with its address, the\n"
		"pid holding it and that process's command line, read from /proc/net and /proc/<pid>/fd.\n"
		"--port answers for one port in one sentence, with each holder's uptime and working folder and\n"
		"the port's name in /etc/services, and exits 2 when nothing listens there.\n"
		"Several processes co-bound to one port with SO_REUSEPORT are called out. Several ports given\n"
		"are answered a sentence each, under a verdict over them; exit 2 when none has a listener.\n\n"
		"Shell equivalents: ss -ltnp or netstat -tlnp = no args; lsof -i :9001 or fuser 9001/tcp = --port 9001.\n\n"
		+ argParser::optionsHelp(spec());
}

Json portCommand::spec() const {
	return Json::object({
		{"tool", "port"},
		{"base", false},
		{"input", nullptr},
		{"primaryList", "ports"},
		{"coveredParams", Json::object({
			{"host", Json::object({{"values", Json::list({"127.0.0.1", "localhost", "::1", "0.0.0.0"})},
				{"note", "dropped host: ft_port reads this machine's own sockets, so the host is always local"
					+ toolMentions::advice("; ft_reach tests a connection")}})},
		})},
		{"data", "protocol, address:port, pid, command"},
		{"examples", Json::list({
			Json::object({{"args", Json::list({"--port", "{port}"})}, {"needs", "listeningPort"}, {"expect", "result"}}),
			Json::object({{"args", Json::list({"--port", "1"})}, {"expect", "noResult"}}),
		})},
		{"description", "What listens on this machine (ss -ltnp, lsof -i :N): "
			"each TCP and UDP socket with address, pid and command. port=N "
			"or ports=[...] answer in a sentence each and flag processes co-bound with SO_REUSEPORT."
			+ toolMentions::advice(" Whether a port accepts a connection: ft_reach.")},
		{"params", Json::object({
			{"port", Json::object({{"type", "integer"}, {"cli", "--port"}, {"placeholder", "n"},
				{"description", "One port, answered in one sentence"}})},
			{"ports", Json::object({{"type", "array"}, {"cli", "positional"}, {"items", Json::object({{"type", "integer"}})},
				{"description", "Several ports, a sentence each"}})},
			{"connections", Json::object({{"type", "boolean"}, {"cli", "--connections"}, {"terse", true},
				{"description", "Add established connections"}})},
		})},
		{"okExits", Json::list({FT_OK, FT_NO_MATCH})},
		{"records", true},
	});
}

int portCommand::run(const Strings& arguments) {
	const parsedArguments parsed = argParser::parseSpec(spec(), arguments);
	procTable::requireProc("port");
	const std::vector<long long> asked = askedPorts(parsed);
	const bool countsConnections = parsed.flags.has("--connections");
	PortConnections connections;
	if(asked.empty()) {
		const std::map<long long, portHolders> every = portHolders::everyPort();
		std::vector<long long> ports;
		for(const auto& [port, holders] : every) ports.push_back(port);
		if(countsConnections) connections = connectionsOn(ports);
		return listPorts(every, connections);
	}
	if(countsConnections) connections = connectionsOn(asked);
	if(asked.size() == 1) return answerPort(asked[0], connections);
	return answerPorts(asked, connections);
}
