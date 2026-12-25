// install.sh on a machine that lacks something: what it names, and the command it gives for each package manager.
#include "files.h"
#include "regex.h"
#include "testEnvironment.h"
#include "toySources.h"

namespace {
	// A PATH with the usual tools and nothing else, so that the machine's own compiler and package manager are not found.
	class bareMachine {
	public:
		explicit bareMachine(testCase& test) : test(test), sources(test) {
			test.makeFolder("bare");
			for(const std::string name : {"sh", "cat", "awk", "tr", "id", "head", "mkdir", "dirname", "basename"}) {
				const programAnswer found = programAnswer::ofShell("command -v " + name);
				if(found.exit != 0) test.stop("this takes the program " + name);
				test.makeLink(text::trim(found.output), "bare/" + name);
			}
			testEnvironment::set("PATH", test.pathOf("bare"));
		}

		// A program that does this in sh.
		void add(const std::string& name, const std::string& script) {
			test.write("bare/" + name, "#!/bin/sh\n" + script + "\n", 0755);
		}

		void addCompiler() { add("c++", "exit 0"); }
		void addMake() { add("make", "exit 0"); }
		// It knows every library but those.
		void addPackages(const std::string& missing) {
			add("pkg-config", "for word in \"$@\"; do case \" " + missing + " \" in *\" $word \"*) exit 1 ;; esac; done");
		}

		programAnswer install() const { return sources.run("install.sh"); }

	private:
		testCase& test;
		toySources sources;
	};

	void commandsOfPackageManagers(testCase& test) {
		const std::vector<std::pair<std::string, std::string>> commands = {
			{"apt-get", "apt-get install libpcre2-dev libssl-dev libzip-dev\n"},
			{"dnf", "dnf install pcre2-devel openssl-devel libzip-devel\n"},
			{"zypper", "zypper install pcre2-devel libopenssl-devel libzip-devel\n"},
			{"pacman", "pacman -S --needed pcre2 openssl libzip\n"},
			{"apk", "apk add pcre2-dev openssl-dev libzip-dev\n"},
			{"brew", "  brew install pcre2 openssl libzip\n"},
		};
		bareMachine machine(test);
		machine.addCompiler();
		machine.addMake();
		machine.addPackages("libpcre2-8 libssl libzip");
		for(const auto& [manager, command] : commands) {
			machine.add(manager, "exit 0");
			const programAnswer run = machine.install();
			test.check("with " + manager, run.exit == 1 && run.complains(command), run.all());
			files::removeFile("bare/" + manager);
		}
		const programAnswer run = machine.install();
		test.check("what is missing is named and nothing else",
			run.complains("- PCRE2, with its headers\n  - OpenSSL 3.0 or newer, with its headers\n"
				"  - libzip, with its headers\n"), run.errors);
		test.check("with no package manager it says so in words", run.complains("the package manager of your system"),
			run.errors);
		test.same("and builds nothing", run.output, "");
	}

	void withoutCompiler(testCase& test) {
		bareMachine machine(test);
		machine.addMake();
		machine.addPackages("");
		machine.add("apt-get", "exit 0");
		programAnswer run = machine.install();
		test.check("a missing compiler is named, and what could not be looked for without it",
			run.exit == 1 && run.complains("a C++20 compiler: there is no c++") && run.complains("Not looked for")
				&& run.complains("apt-get install g++ libbz2-dev\n"), run.all());

		machine.add("c++", "[ \"$1\" = --version ] || exit 1\necho 'c++ 9.4.0'");
		run = machine.install();
		test.check("one that is too old is told by its version",
			run.exit == 1 && run.complains("c++ 9.4.0 does not compile the C++20") && run.complains("CXX=g++-13"), run.all());
	}

	void withoutPkgConfig(testCase& test) {
		bareMachine machine(test);
		machine.addCompiler();
		machine.add("dnf", "exit 0");
		const programAnswer run = machine.install();
		test.check("without pkg-config no library is called missing, and the command names them all",
			run.exit == 1 && run.complains("GNU make: there is no make") && run.complains("there is no pkg-config")
				&& run.complains("Not looked for, as that takes one of the above: PCRE2 OpenSSL zlib")
				&& run.complains("dnf install make pkgconf-pkg-config pcre2-devel openssl-devel zlib-devel"), run.all());
	}

	void onMacos(testCase& test) {
		bareMachine machine(test);
		machine.addPackages("");
		machine.add("brew", "exit 0");
		const programAnswer run = machine.install();
		test.check("compiler and make come from Apple, not from brew",
			run.exit == 1 && run.complains("xcode-select --install") && !run.complains("brew install"), run.all());
	}

	void everyLibraryOfTheBuild(testCase& test) {
		const std::string makefile = files::read(toySources::original() + "/Makefile").value_or("");
		const std::string script = files::read(toySources::original() + "/install.sh").value_or("");
		const std::vector<regex::match> lists = regex::all("~^(?:CORE|FULL)_PACKAGES := (.+)$~m", makefile);
		test.check("the Makefile has its two lists of libraries", lists.size() == 2);
		for(const regex::match& list : lists) {
			for(const std::string& library : text::split(" ", list[1])) {
				test.check("install.sh looks for " + library, regex::matches("~\"\\$pkgConfig\" .*\\b" + library + "\\b~", script));
			}
		}
	}

	const testGroup GROUP("install", {{"commands of package managers", commandsOfPackageManagers},
		{"without a compiler", withoutCompiler}, {"without pkg-config", withoutPkgConfig}, {"on macOS", onMacos},
		{"every library of the build", everyLibraryOfTheBuild}});
}
