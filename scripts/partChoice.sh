# shellcheck shell=sh disable=SC2034 # The scripts that read this use the variables.
# What install.sh and uninstall.sh both ask: which parts, and where. Read by them with ".", never run.

ALL_PARTS="ft mcp hook leanft codeloop"
SERVER_NAME=ftmcp

prefix=${PREFIX:-${HOME:?is not set}/.local}
parts=${PARTS:-$ALL_PARTS}

fail() {
	echo "$(basename "$0"): $*" >&2
	exit 1
}

# isOneOf <word> <words>
isOneOf() {
	case " $2 " in
		*" $1 "*) return 0 ;;
	esac
	return 1
}

# A path with a space in it needs quotes in a command that is copied.
asShellWord() {
	case $1 in
		*[!A-Za-z0-9/._+:@%,-]*) echo "'$(echo "$1" | sed "s/'/'\\\\''/g")'" ;;
		*) echo "$1" ;;
	esac
}

# A shell leaves the ~ of --prefix=~/x as it is.
settlePrefix() {
	case $prefix in
		'') fail "--prefix needs a folder" ;;
		'~') prefix=$HOME ;;
		'~'/*) prefix=$HOME/${prefix#'~'/} ;;
		/*) ;;
		*) prefix=$PWD/$prefix ;;
	esac
	bin=${prefix%/}/bin
}

settleParts() {
	parts=$(echo "$parts" | tr ',' ' ')
	[ -n "$(echo "$parts" | tr -d ' ')" ] || fail "--parts names no part; there are $ALL_PARTS"
	for part in $parts; do
		isOneOf "$part" "$ALL_PARTS" || fail "there is no part '$part'; there are $ALL_PARTS"
	done
}
