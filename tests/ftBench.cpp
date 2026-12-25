// Times ft on large files: the median time and the peak memory of each command, beside those of another build of it.
//   ft-bench --against=<folder of the other build> [--bin=<folder>] [--runs=5] [--only=grep]
#include "fail.h"
#include "files.h"
#include "json.h"
#include "process.h"
#include "regex.h"
#include "text.h"
#include "wallClock.h"

#include <algorithm>
#include <array>
#include <csignal>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <map>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

namespace {
	constexpr int LOG_LINES = 2000000;
	constexpr int TREE_FILES = 20000;
	constexpr int TREE_FOLDERS = 100;
	constexpr int RECORDS = 300000;
	constexpr double LOOK_SECONDS = 0.0002;

	struct benchOptions {
		std::string other;
		std::string own;
		std::size_t runs;
		std::string only;
	};

	benchOptions optionsFrom(const Strings& arguments) {
		std::map<std::string, std::string> given = {{"bin", files::folderOf(process::ownPath())}, {"runs", "5"}};
		for(const std::string& argument : arguments) {
			const std::optional<regex::match> option = regex::first("~^--(against|bin|runs|only)=(.+)$~", argument);
			if(!option) fail("unknown argument " + argument + "; there are --against=, --bin=, --runs= and --only=");
			given[(*option)[1]] = (*option)[2];
		}
		if(!given.contains("against")) fail("--against=<folder> names the build to compare with");
		const long long runs = text::toInteger(given["runs"]);
		if(runs < 1 || runs % 2 == 0) fail("--runs takes an odd number, so that one run is the median");
		const benchOptions options = {given["against"] + "/ft", given["bin"] + "/ft", static_cast<std::size_t>(runs),
			given["only"]};
		for(const std::string& program : {options.other, options.own}) {
			if(!files::isExecutable(program)) fail(program + " is no program");
		}
		return options;
	}

	// The files the commands read, made in a temporary folder.
	class benchFiles {
	public:
		benchFiles() {
			removeAbandoned();
			std::filesystem::create_directories(folder);
			writeLog();
			writeRecords();
			writeTree();
		}

		~benchFiles() {
			std::error_code problem;
			std::filesystem::remove_all(folder, problem);
			if(problem) console::err("cannot remove " + folder + ": " + problem.message() + "\n");
		}

		std::string log() const { return folder + "/access.log"; }
		std::string records() const { return folder + "/records.json"; }
		std::string message() const { return folder + "/message.json"; }
		std::string tree() const { return folder + "/tree"; }

	private:
		static constexpr const char* PREFIX = "ft-bench-";
		std::string folder = std::filesystem::temp_directory_path().string() + "/" + PREFIX + std::to_string(::getpid());

		// Ctrl-C leaves the files of a run, so the next one removes them.
		static void removeAbandoned() {
			for(const auto& entry : std::filesystem::directory_iterator(std::filesystem::temp_directory_path())) {
				const std::string name = entry.path().filename();
				if(!text::startsWith(name, PREFIX)) continue;
				const long long pid = text::toInteger(text::part(name, static_cast<long long>(std::string_view(PREFIX).size())));
				if(pid > 0 && ::kill(static_cast<pid_t>(pid), 0) != 0) std::filesystem::remove_all(entry.path());
			}
		}

		// On a full disk the commands would be timed on a part of the file.
		static void finish(std::ofstream& output, const std::string& path) {
			output.close();
			if(!output) fail("cannot write " + path);
		}

		static void write(const std::string& path, const std::string& content) {
			if(!files::write(path, content)) fail("cannot write " + path + ": " + files::lastProblem());
		}

		void writeLog() const {
			constexpr std::array<int, 5> STATUSES = {200, 200, 200, 404, 500};
			std::ofstream output(log(), std::ios::binary);
			for(int line = 0; line < LOG_LINES; line++) {
				output << text::format("10.0.%d.%d - - [22/Dec/2026:03:%02d:%02d +0000] \"GET /item/%d HTTP/1.1\" %d %lld\n",
					line % 200, line % 251, line / 60 % 60, line % 60, line % 5000,
					STATUSES[static_cast<std::size_t>(line) % STATUSES.size()], line * 37LL % 90000);
			}
			output << "the needle\n";
			finish(output, log());
		}

		void writeRecords() const {
			std::ofstream output(records(), std::ios::binary);
			output << "[";
			for(int index = 0; index < RECORDS; index++) {
				if(index > 0) output << ",";
				output << Json::object({{"id", index}, {"name", "item " + std::to_string(index)}, {"price", index / 4.0},
					{"tags", Json::list({"a", "b"})}, {"stock", index % 7 == 0}}).plain();
			}
			output << "]";
			finish(output, records());
			write(message(), "{\"id\":1,\"name\":\"x\"}");
		}

		void writeTree() const {
			for(int index = 0; index < TREE_FILES; index++) {
				const std::string number = std::to_string(index);
				const std::string inside = tree() + "/" + std::to_string(index % TREE_FOLDERS);
				if(index < TREE_FOLDERS) std::filesystem::create_directories(inside);
				write(inside + "/file" + number + ".php", "<?php\nfunction item" + number + "() {\n\treturn " + number
					+ ";\n}\n" + text::repeat("// filler\n", index % 90));
			}
		}
	};

	struct bench {
		std::string name;
		Strings arguments;
		std::string input = "/dev/null";
		int exit = 0;
	};

	std::vector<bench> benchesOf(const benchFiles& files) {
		const std::string lastName = "[" + std::to_string(RECORDS - 1) + "].name";
		return {
			{"help", {"help"}},
			{"show 3 lines", {"show", files.tree() + "/7/file7.php", "1", "3"}},
			{"json, small, stdin", {"json", "--stdin"}, files.message()},
			{"json, 24 MB, stdin", {"json", "--stdin", "--path", lastName}, files.records()},
			{"json, 24 MB, file", {"json", "--path", lastName, files.records()}},
			{"grep, rare match", {"grep", "needle", files.log()}},
			{"grep -c, regex", {"grep", "-c", "/item/1\\d+ .* 404", files.log()}},
			{"grep -r, 20,000 files", {"grep", "-r", "item19999\\(", files.tree()}},
			{"show, end of log", {"show", "--last", "10", files.log()}},
			{"replace, every line", {"replace", "--dry", "HTTP/1.1", "HTTP/2", files.log()}},
			{"replace, no match", {"replace", "no such text", "x", files.log()}, "/dev/null", FT_NO_MATCH},
			{"rereplace, first match", {"rereplace", "--dry", "--first", "item/(\\d+)", "thing/$1", files.log()}},
			{"tally by status", {"tally", "--field", "status", files.log()}},
			{"stats of bytes", {"stats", "--field", "bytes", files.log()}},
			{"find by name", {"find", "--name", "*99.php", files.tree()}},
			{"du", {"du", files.tree()}},
			{"hash the tree", {"hash", files.tree()}},
		};
	}

	struct measurement {
		double milliseconds = 0;
		// 0 when the program ended before the first look.
		double megabytes = 0;
	};

	pid_t started(const std::string& program, const bench& work) {
		Strings command = {program};
		command.insert(command.end(), work.arguments.begin(), work.arguments.end());
		std::vector<char*> arguments;
		for(std::string& argument : command) arguments.push_back(argument.data());
		arguments.push_back(nullptr);
		posix_spawn_file_actions_t streams;
		if(posix_spawn_file_actions_init(&streams) != 0) fail("cannot start " + program);
		pid_t pid = 0;
		const bool isStarted =
			posix_spawn_file_actions_addopen(&streams, STDIN_FILENO, work.input.c_str(), O_RDONLY, 0) == 0
			&& posix_spawn_file_actions_addopen(&streams, STDOUT_FILENO, "/dev/null", O_WRONLY, 0) == 0
			&& posix_spawn_file_actions_addopen(&streams, STDERR_FILENO, "/dev/null", O_WRONLY, 0) == 0
			&& ::posix_spawn(&pid, program.c_str(), &streams, nullptr, arguments.data(), environ) == 0;
		posix_spawn_file_actions_destroy(&streams);
		if(!isStarted) fail("cannot start " + program);
		return pid;
	}

	// The most memory the process has had so far, in megabytes.
	double peakOf(pid_t pid) {
		const std::string status = files::read("/proc/" + std::to_string(pid) + "/status").value_or("");
		const std::optional<regex::match> peak = regex::first("~VmHWM:\\s+(\\d+)~", status);
		if(!peak) return 0;
		return text::toReal((*peak)[1]) / 1024;
	}

	// A run that ends with another exit code did not do the work, so its time means nothing.
	measurement runOnce(const std::string& program, const bench& work) {
		measurement run;
		const double start = wallClock::preciseNow();
		const pid_t pid = started(program, work);
		int status = 0;
		while(::waitpid(pid, &status, WNOHANG) == 0) {
			run.megabytes = std::max(run.megabytes, peakOf(pid));
			wallClock::sleep(LOOK_SECONDS);
		}
		run.milliseconds = (wallClock::preciseNow() - start) * 1000;
		if(!WIFEXITED(status) || WEXITSTATUS(status) != work.exit) {
			fail(program + " " + text::join(" ", work.arguments) + " did not end with exit " + std::to_string(work.exit));
		}
		return run;
	}

	// The median time and the highest peak of an odd number of runs.
	measurement middleOf(std::vector<measurement> runs) {
		std::ranges::sort(runs, {}, &measurement::milliseconds);
		const double peak = std::ranges::max(runs, {}, &measurement::megabytes).megabytes;
		return {runs[runs.size() / 2].milliseconds, peak};
	}

	std::string shownPeak(double megabytes) {
		if(megabytes == 0) return "not seen";
		return text::format("%.1f MB", megabytes);
	}

	void compare(const benchOptions& options) {
		const benchFiles files;
		console::out(text::format("%-24s %12s %12s %8s %10s %10s\n", "", "other", "this", "faster", "other", "this"));
		for(const bench& work : benchesOf(files)) {
			if(!text::contains(work.name, options.only)) continue;
			std::vector<measurement> otherRuns;
			std::vector<measurement> ownRuns;
			// The two take turns, so that what else the machine does meanwhile falls on both.
			while(ownRuns.size() < options.runs) {
				otherRuns.push_back(runOnce(options.other, work));
				ownRuns.push_back(runOnce(options.own, work));
			}
			const measurement other = middleOf(otherRuns);
			const measurement own = middleOf(ownRuns);
			console::out(text::format("%-24s %9.1f ms %9.1f ms %7.1fx %10s %10s\n", work.name.c_str(), other.milliseconds,
				own.milliseconds, other.milliseconds / own.milliseconds, shownPeak(other.megabytes).c_str(),
				shownPeak(own.megabytes).c_str()));
			console::flush();
		}
	}
}

int main(int count, char** arguments) {
	process::rememberOwnPath(arguments[0]);
	const Strings given(arguments + 1, arguments + count);
	const std::optional<ftError> error = failureOf([&] { compare(optionsFrom(given)); });
	if(error) console::err(error->message + "\n");
	console::flush();
	if(error) return FT_ERROR;
	return FT_OK;
}
