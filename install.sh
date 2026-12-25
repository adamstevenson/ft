#!/bin/sh
# Builds ft and the programs beside it and installs them. "./install.sh --help" says how to use it.
# It is written for any POSIX sh, as not every system has bash.
set -eu
unset CDPATH

root=$(cd "$(dirname "$0")" && pwd)
. "$root/scripts/partChoice.sh"
registers=no
probe=$root/build/probe
compiler=${CXX:-c++}
make=${MAKE:-make}
pkgConfig=${PKG_CONFIG:-pkg-config}

usage() {
	cat <<'END'
usage: ./install.sh [--prefix <folder>] [--parts "<part> ..."] [--register]

Builds the programs, copies them into <folder>/bin and says what to do next with each.

  --prefix <folder>   where they go; the default is ~/.local
  --parts "<part>..." which ones, by name; the default is all of them:
                        ft      the command line, ft and ft-full
                        mcp     ft-mcp, the MCP server
                        hook    ft-hook, hooks for Claude Code
                        leanft  leanft, the switch for the lean-ft agent
                        codeloop  codeloop, which has Claude Code work on a task until the tests pass; needs mcp
  --register          also registers ft-mcp with Claude Code, for every project
  --help              prints this

PREFIX and PARTS in the environment do the same as the options. CXX, PKG_CONFIG and MAKE name other programs to
build with, and JOBS is how many compilers run at once.
No setting of Claude Code is changed, except that --register adds the server.
END
}

readOptions() {
	while [ $# -gt 0 ]; do
		case $1 in
			--help | -h)
				usage
				exit 0
				;;
			--register) registers=yes ;;
			--prefix=*) prefix=${1#*=} ;;
			--parts=*) parts=${1#*=} ;;
			--prefix | --parts)
				[ $# -gt 1 ] || fail "$1 needs a value; --help shows how"
				if [ "$1" = --prefix ]; then prefix=$2; else parts=$2; fi
				shift
				;;
			*) fail "there is no option '$1'; --help lists them" ;;
		esac
		shift
	done
}

# make, and the shell that it starts, would read these characters as something else and install into another folder.
checkPrefix() {
	case $prefix in
		*[\$\`\"\\]*) fail "--prefix cannot have a \$, a \`, a \" or a \\ in it" ;;
	esac
}

# Before the build, which takes minutes.
checkRegistering() {
	[ $registers = yes ] || return 0
	isOneOf mcp "$parts" || fail "--register is for the part mcp, which --parts leaves out"
	hasProgram claude || fail "--register needs the program claude, which is not on the PATH. Nothing was built. Without" \
		"--register the programs are installed all the same, and this registers the server later:
  $(registration)"
}

# The command line that has Claude Code start the server in every project.
registration() {
	echo "claude mcp add --scope user $SERVER_NAME -- $(asShellWord "$bin/ft-mcp")"
}

# What the build takes, with the package that has it for each package manager. A - is part of the system there.
requirements() {
	cat <<'END'
name        apt-get              dnf                zypper             pacman  apk         brew
compiler    g++                  gcc-c++            gcc-c++            gcc     g++         -
make        make                 make               make               make    make        -
pkg-config  pkg-config           pkgconf-pkg-config pkgconf-pkg-config pkgconf pkgconf     pkgconf
PCRE2       libpcre2-dev         pcre2-devel        pcre2-devel        pcre2   pcre2-dev   pcre2
OpenSSL     libssl-dev           openssl-devel      libopenssl-devel   openssl openssl-dev openssl
zlib        zlib1g-dev           zlib-devel         zlib-devel         zlib    zlib-dev    -
liblzma     liblzma-dev          xz-devel           xz-devel           xz      xz-dev      xz
bzip2       libbz2-dev           bzip2-devel        libbz2-devel       bzip2   bzip2-dev   -
zstd        libzstd-dev          libzstd-devel      libzstd-devel      zstd    zstd-dev    zstd
brotli      libbrotli-dev        brotli-devel       libbrotli-devel    brotli  brotli-dev  brotli
libcurl     libcurl4-openssl-dev libcurl-devel      libcurl-devel      curl    curl-dev    -
libzip      libzip-dev           libzip-devel       libzip-devel       libzip  libzip-dev  libzip
END
}

hasProgram() {
	command -v "$1" >/dev/null 2>&1
}

# compiles <libraries>, with a program on stdin. What the compiler says goes to $probe.log.
compiles() {
	mkdir -p "$root/build"
	# shellcheck disable=SC2086 # CXX and the libraries may be several words.
	$compiler -std=c++20 -x c++ - -o "$probe" $1 >"$probe.log" 2>&1
}

# What the sources use that came last to the compilers.
compilesOurCode() {
	compiles '' <<'END'
#include <algorithm>
#include <bit>
#include <charconv>
#include <cstdint>
#include <ranges>
#include <span>
#include <string>
struct pair { int first = 0; int second = 0; };
int main() {
	const std::string digits = "1.5";
	double number = 0;
	std::from_chars(digits.data(), digits.data() + digits.size(), number);
	const pair both{.second = static_cast<int>(std::bit_cast<std::uint64_t>(number) >> 63)};
	const std::span<const char> characters(digits);
	return both.second + static_cast<int>(std::ranges::count(characters | std::views::drop(1), 'x'));
}
END
}

hasBzip2() {
	compiles -lbz2 <<'END'
#include <bzlib.h>
int main() {
	return BZ2_bzlibVersion() == nullptr;
}
END
}

hasRequirement() {
	case $1 in
		compiler) compilesOurCode ;;
		make) hasProgram "$make" ;;
		pkg-config) hasProgram "$pkgConfig" ;;
		PCRE2) "$pkgConfig" --exists libpcre2-8 ;;
		OpenSSL) "$pkgConfig" --atleast-version=3.0 libssl libcrypto ;;
		zlib) "$pkgConfig" --exists zlib ;;
		liblzma) "$pkgConfig" --exists liblzma ;;
		bzip2) hasBzip2 ;;
		zstd) "$pkgConfig" --exists libzstd ;;
		brotli) "$pkgConfig" --exists libbrotlidec libbrotlienc ;;
		libcurl) "$pkgConfig" --exists libcurl ;;
		libzip) "$pkgConfig" --exists libzip ;;
	esac
}

# Whether the program that a requirement is looked for with is itself missing.
cannotTell() {
	case $1 in
		compiler | make | pkg-config) return 1 ;;
		bzip2) isOneOf compiler "$missing" ;;
		*) isOneOf pkg-config "$missing" ;;
	esac
}

describe() {
	case $1 in
		compiler)
			# shellcheck disable=SC2086 # CXX may be several words.
			if hasProgram ${compiler%% *}; then
				echo "a newer C++ compiler: $($compiler --version 2>/dev/null | head -n 1) does not compile the C++20 that" \
					"ft uses; $probe.log has its words. If a newer one is here, name it: CXX=g++-13 ./install.sh"
			else
				echo "a C++20 compiler: there is no $compiler"
			fi
			;;
		make) echo "GNU make: there is no $make" ;;
		pkg-config) echo "pkg-config: there is no $pkgConfig" ;;
		OpenSSL) echo "OpenSSL 3.0 or newer, with its headers" ;;
		*) echo "$1, with its headers" ;;
	esac
}

packageManager() {
	for manager in apt-get dnf zypper pacman apk brew; do
		if hasProgram $manager; then
			echo $manager
			return
		fi
	done
}

# packagesOf <package manager> <name>...
packagesOf() {
	manager=$1
	shift
	requirements | awk -v manager="$manager" -v names="$*" '
		NR == 1 { for(i = 2; i <= NF; i++) if($i == manager) column = i }
		NR > 1 && $column != "-" && index(" " names " ", " " $1 " ") { printf " %s", $column }'
}

installCommand() {
	manager=$1
	shift
	asRoot='sudo '
	[ "$(id -u)" != 0 ] || asRoot=
	case $manager in
		pacman) echo "${asRoot}pacman -S --needed$(packagesOf pacman "$@")" ;;
		apk) echo "${asRoot}apk add$(packagesOf apk "$@")" ;;
		brew) echo "brew install$(packagesOf brew "$@")" ;;
		*) echo "$asRoot$manager install$(packagesOf "$manager" "$@")" ;;
	esac
}

sayHowToInstall() {
	manager=$(packageManager)
	if [ -z "$manager" ]; then
		echo "Install these with the package manager of your system, headers included."
		return
	fi
	if [ "$manager" = brew ] && { isOneOf compiler "$missing" || isOneOf make "$missing"; }; then
		echo "Apple's command line tools have the compiler and make:"
		echo "  xcode-select --install"
	fi
	# shellcheck disable=SC2086 # A word for each name.
	[ -n "$(packagesOf "$manager" $missing $untold)" ] || return 0
	echo "This installs what is missing:"
	# shellcheck disable=SC2086
	echo "  $(installCommand "$manager" $missing $untold)"
}

checkRequirements() {
	missing=
	untold=
	for name in $(requirements | awk 'NR > 1 { print $1 }'); do
		if cannotTell "$name"; then
			untold="$untold $name"
		elif ! hasRequirement "$name"; then
			missing="$missing $name"
		fi
	done
	[ -n "$missing" ] || return 0
	{
		echo "install.sh: the build needs what is not here:"
		for name in $missing; do echo "  - $(describe "$name")"; done
		[ -z "$untold" ] || echo "Not looked for, as that takes one of the above:$untold."
		sayHowToInstall
	} >&2
	exit 1
}

processors() {
	getconf _NPROCESSORS_ONLN 2>/dev/null || nproc 2>/dev/null || echo 2
}

build() {
	log=$root/build/install.log
	mkdir -p "$root/build"
	echo "Building $(echo "$parts" | tr -s ' '). This may take a few minutes."
	if "$make" -s -C "$root" -j "${JOBS:-$(processors)}" install PREFIX="$prefix" PARTS="$parts" CXX="$compiler" \
		PKG_CONFIG="$pkgConfig" >"$log" 2>&1; then return; fi
	tail -n 60 "$log" >&2
	fail "that did not work. The end of the log is above, and all of it is in $log"
}

sayNextStep() {
	case $1 in
		ft) echo "  ft       'ft help' lists its commands." ;;
		mcp)
			[ $registers = no ] || return 0
			echo "  ft-mcp   Register it with Claude Code, once for all projects:"
			echo "             $(registration)"
			;;
		hook) echo "  ft-hook  Its hooks are off. 'ft-hook on' turns them on, and 'ft-hook status' shows them." ;;
		leanft) echo "  leanft   The lean-ft agent is off. 'leanft on' turns it on, and 'leanft status' shows it." ;;
		codeloop) echo "  codeloop 'codeloop --help' says how to give it a task. It needs ft-mcp beside it." ;;
	esac
}

nextSteps() {
	for part in $ALL_PARTS; do
		if isOneOf "$part" "$parts"; then sayNextStep "$part"; fi
	done
}

sayWhatIsNext() {
	steps=$(nextSteps)
	echo "Installed in $bin.${steps:+ Next:}"
	[ -z "$steps" ] || echo "$steps"
	case ":$PATH:" in
		*":$bin:"*) ;;
		*) echo "$bin is not on your PATH. Add it, or call the programs by their whole path." ;;
	esac
}

register() {
	registered=$(claude mcp get $SERVER_NAME 2>/dev/null </dev/null) || registered=
	case $registered in
		'')
			claude mcp add --scope user $SERVER_NAME -- "$bin/ft-mcp" ||
				fail "the programs are installed, but Claude Code did not take the registration. To try again: $(registration)"
			echo "$SERVER_NAME is registered with Claude Code. Sessions that start from now on have its tools."
			;;
		*" $bin/ft-mcp"*) echo "$SERVER_NAME is registered with Claude Code already." ;;
		*)
			fail "the programs are installed, but Claude Code has another program registered as $SERVER_NAME." \
				"'claude mcp get $SERVER_NAME' shows it, and 'claude mcp remove $SERVER_NAME' takes it out"
			;;
	esac
}

readOptions "$@"
settlePrefix
checkPrefix
settleParts
checkRegistering
checkRequirements
build
sayWhatIsNext
[ $registers = no ] || register
