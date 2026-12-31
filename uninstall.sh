#!/bin/sh
# Takes out what install.sh and the switches of ft-hook and leanft put in. "./uninstall.sh --help" says how to use it.
set -eu
unset CDPATH

root=$(cd "$(dirname "$0")" && pwd)
. "$root/scripts/partChoice.sh"
purges=no
isDry=no
claudeFolder=${CLAUDE_CONFIG_DIR:-$HOME/.claude}
settings=$claudeFolder/settings.json
registrations=${CLAUDE_CONFIG_DIR:-$HOME}/.claude.json

usage() {
	cat <<'END'
usage: ./uninstall.sh [--prefix <folder>] [--parts "<part> ..."] [--purge] [--dry-run]

Turns leanft and the hooks of ft-hook off in Claude Code's settings, takes out the registration of ft-mcp, and removes
the programs from <folder>/bin. It may be run again, and when only some parts were installed.

  --prefix <folder>   where they are; the default is ~/.local
  --parts "<part>..." only these of ft, mcp, hook, leanft and codeloop
  --purge             also removes ft's settings file, its state and the logs of its hooks, which stay otherwise
  --dry-run           shows what would be done and changes nothing
  --help              prints this

PREFIX and PARTS in the environment do the same as the options.
Settings of a single project stay: run 'leanft off --project <folder>' and 'ft-hook off --project <folder>' first
where you turned them on with --project. So does a registration of ft-mcp for one project, which
'claude mcp remove ftmcp' takes out in that project's folder.
END
}

readOptions() {
	while [ $# -gt 0 ]; do
		case $1 in
			--help | -h)
				usage
				exit 0
				;;
			--purge) purges=yes ;;
			--dry-run) isDry=yes ;;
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

checkPurging() {
	[ $purges = yes ] || return 0
	for part in $ALL_PARTS; do
		isOneOf "$part" "$parts" || fail "--purge goes with all parts, as the settings are for all of them"
	done
}

isThere() {
	[ -e "$1" ] || [ -L "$1" ]
}

# Somebody who gave the wrong folder would otherwise take the silence for success.
sayIfNothingIsThere() {
	for program in ft ft-full ft-mcp ft-hook leanft codeloop; do
		if isThere "$bin/$program"; then return 0; fi
	done
	echo "No program of ft is in $bin. If they were installed elsewhere, name the folder with --prefix."
}

# turnOff <program> <word for off>: takes the entries of the program here out of Claude Code's settings, and leaves
# those of another installation. A program that fails at that is not removed, as Claude Code would go on calling it.
turnOff() {
	program=$1
	action=$2
	set -- "$action" --calling "$bin/$program"
	# The entries that a link to what was built wrote name the build.
	if isLinkToBuild "$program"; then set -- "$@" --calling "$root/build/$program"; fi
	[ $isDry = no ] || set -- "$@" --dry-run
	if ! [ -x "$bin/$program" ]; then
		hasEntries "$program" || return 0
		[ -x "$root/build/$program" ] || {
			settleEntriesWithoutProgram "$program"
			return 0
		}
	fi
	# The build that installed it can do the same.
	asked=
	for switch in "$bin/$program" "$root/build/$program"; do
		[ -x "$switch" ] || continue
		asked=${asked:-$switch}
		if said=$("$switch" "$@" 2>&1 </dev/null); then
			[ -z "$said" ] || printf '%s\n' "$said" | withoutPreview
			return 0
		fi
		isOlder "$said" || break
	done
	hasEntries "$program" || return 0
	[ -z "$said" ] || echo "$said" >&2
	if isOlder "$said"; then
		fail "$program is older than this script, which can therefore not tell the entries of this installation from" \
			"others in $settings. Install this version with $(installCommand "$program"), or take all entries of" \
			"$program out with '$(asShellWord "$asked") off'. Then run this again; no program is removed"
	fi
	fail "'$program $action' did not work, and $settings names $program. Take its entries out first;" \
		"no program is removed"
}

# Whether a program said that it does not know --calling, as one built before 1.0.0 was published does.
isOlder() {
	case $1 in
		*'there is no option --calling'*) return 0 ;;
	esac
	return 1
}

settleEntriesWithoutProgram() {
	if areEntriesOfOthers "$1"; then
		echo "kept: the entries of $1 in $settings, which call the $1 of another installation"
		return 0
	fi
	fail "$bin/$1 is gone, but $settings has its entries, and $1 is what takes them out. Install it again with" \
		"$(installCommand "$1"), then run this again; no program is removed"
}

# A dry run of leanft and one of ft-hook each show the settings as they would be without the entries of that program
# alone, and so never as both of them leave the file. Its name is enough.
withoutPreview() {
	awk 'isCut { next }
		/^--- .* would become:$/ { sub(/^---/, "would change:"); sub(/ would become:$/, ""); isCut = 1 }
		{ print }'
}

# The command that brings the program back to where it was.
installCommand() {
	where=
	[ "$prefix" = "$HOME/.local" ] || where="--prefix $(asShellWord "$prefix") "
	echo "./install.sh $where--parts ${1#ft-}"
}

# What follows the program's name in the command of a hook, '.../ft-hook' ftGuard or '.../leanft' hook autoCheck, and
# not in a permission that a person gave, Bash(leanft status).
hookWords() {
	case $1 in
		leanft) echo "['\"\\\\]* hook ['\"\\\\]*[[:alpha:]]" ;;
		*) echo "['\"\\\\]* ['\"\\\\]*[[:lower:]]+[[:upper:]]" ;;
	esac
}

# Whether Claude Code's settings hold a hook of the program, or what else leanft adds, of which it keeps a record.
hasEntries() {
	if grep -Eq "$1$(hookWords "$1")" "$settings" 2>/dev/null; then return 0; fi
	[ "$1" = leanft ] && isThere "$claudeFolder/leanft.json"
}

# Whether each entry names a program that is there, and so, when there is none here, that of another installation. A path
# that cannot be read for certain is none.
areEntriesOfOthers() {
	called=$(calledPrograms "$1")
	[ -n "$called" ] || return 1
	printf '%s\n' "$called" | while IFS= read -r path; do
		# shellcheck disable=SC2016 # The settings hold these words.
		case $path in
			/*) ;;
			'~/'* | '$HOME/'* | '${HOME}/'*) path=$HOME/${path#*/} ;;
			*) exit 1 ;;
		esac
		if ! [ -f "$path" ] || ! [ -x "$path" ]; then exit 1; fi
	done
}

# The path of the program in each hook and in the record of leanft, a line each.
calledPrograms() {
	grep -Eo "('[^']*|[^][:space:]\"'\\\\=;&|()\`]*)$1$(hookWords "$1")" "$settings" 2>/dev/null |
		sed -E "s|^'||; s|^(.*$1).*|\\1|"
	[ "$1" = leanft ] || return 0
	sed -n 's/.*"program": *"\([^"]*\)".*/\1/p' "$claudeFolder/leanft.json" 2>/dev/null || return 0
}

isLinkToBuild() {
	[ "$(realFile "$bin/$1")" = "$(realFile "$root/build/$1")" ]
}

# Without the links in its path; as it is when it is not there.
realFile() {
	readlink -f "$1" 2>/dev/null || echo "$1"
}

deregister() {
	if ! command -v claude >/dev/null 2>&1; then
		if isRegistered; then
			echo "kept: the registration of $SERVER_NAME in $registrations, as there is no program claude to take it out"
		fi
		return 0
	fi
	removeRegistration
	# claude shows one that was made for a single project only in that project's folder.
	if [ $isDry = no ] && isRegistered; then
		echo "kept: a registration of $bin/ft-mcp in $registrations, made for one project;" \
			"'claude mcp remove $SERVER_NAME' takes it out in that project's folder"
	fi
}

isRegistered() {
	grep -qF "\"$bin/ft-mcp\"" "$registrations" 2>/dev/null
}

removeRegistration() {
	registered=$(claude mcp get $SERVER_NAME 2>/dev/null </dev/null) || return 0
	case $registered in
		*" $bin/ft-mcp"*) ;;
		*)
			echo "kept: the registration of $SERVER_NAME with Claude Code, which starts another program"
			return 0
			;;
	esac
	if [ $isDry = yes ]; then
		echo "would run: claude mcp remove --scope user $SERVER_NAME"
	else
		claude mcp remove --scope user $SERVER_NAME ||
			echo "kept: the registration of $SERVER_NAME; 'claude mcp get $SERVER_NAME' shows where it is" >&2
	fi
}

remove() {
	isThere "$1" || return 0
	if [ $isDry = yes ]; then
		echo "would remove: $1"
	else
		rm -rf "$1"
		echo "removed: $1"
	fi
}

removePrograms() {
	if isOneOf ft "$parts"; then remove "$bin/ft"; fi
	if isOneOf mcp "$parts"; then remove "$bin/ft-mcp"; fi
	if isOneOf hook "$parts"; then remove "$bin/ft-hook"; fi
	if isOneOf leanft "$parts"; then remove "$bin/leanft"; fi
	if isOneOf codeloop "$parts"; then remove "$bin/codeloop"; fi
	# ft and ft-mcp both start it.
	for program in ft:ft ft-mcp:mcp; do
		if isThere "$bin/${program%:*}" && ! isOneOf "${program#*:}" "$parts"; then return 0; fi
	done
	remove "$bin/ft-full"
}

# What the programs wrote as they ran.
settleLeftovers() {
	for path in "${XDG_CONFIG_HOME:-$HOME/.config}/ft" "${XDG_STATE_HOME:-$HOME/.local/state}/ft" \
		"$claudeFolder/clean-code-state" "$claudeFolder/review-gate-skips.log" \
		"$claudeFolder/clean-code-gate-skips.log"; do
		if [ $purges = yes ]; then
			remove "$path"
		elif isThere "$path"; then
			echo "kept: $path (--purge removes it)"
		fi
	done
	if [ -n "${FT_CONFIG:-}" ] && isThere "$FT_CONFIG"; then echo "kept: $FT_CONFIG, which FT_CONFIG names"; fi
}

# They hold settings of the person's own, so --purge leaves them too.
sayCopiesOfSettings() {
	count=0
	for copy in "$settings".bak-ft-hook-* "$settings".bak-leanft-*; do
		if isThere "$copy"; then count=$((count + 1)); fi
	done
	[ $count = 0 ] || echo "kept: copies of your settings from before a change ($count), $settings.bak-*;" \
		"remove them when you no longer want them"
}

readOptions "$@"
settlePrefix
settleParts
checkPurging
sayIfNothingIsThere
if isOneOf leanft "$parts"; then turnOff leanft uninstall; fi
if isOneOf hook "$parts"; then turnOff ft-hook off; fi
if isOneOf mcp "$parts"; then deregister; fi
removePrograms
settleLeftovers
sayCopiesOfSettings
