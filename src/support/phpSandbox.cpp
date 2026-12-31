#include "phpSandbox.h"

namespace {
	const Strings DISABLED_FUNCTIONS = {
		// Start a program or another process.
		"exec", "shell_exec", "system", "passthru", "proc_open", "popen", "pcntl_exec", "pcntl_fork", "pcntl_forkx",
		"pcntl_rfork", "pcntl_unshare", "mail", "mb_send_mail", "imap_open", "imap_mail",
		// Reach other processes, or change what this one is held to.
		"posix_kill", "posix_setsid", "posix_setpgid", "proc_nice", "pcntl_setpriority", "pcntl_setns", "dl", "putenv",
		"ini_set", "ini_alter", "syslog",
		// Open a connection. A name lookup carries data out as well.
		"fsockopen", "pfsockopen", "stream_socket_client", "stream_socket_server", "stream_socket_pair",
		"socket_create", "socket_create_listen", "socket_create_pair", "socket_connect", "socket_addrinfo_lookup",
		"socket_addrinfo_connect", "socket_addrinfo_bind", "curl_init", "curl_exec", "curl_multi_init",
		"curl_multi_exec", "ftp_connect", "ftp_ssl_connect", "gethostbyname", "gethostbynamel", "gethostbyaddr",
		"dns_get_record", "dns_check_record", "checkdnsrr", "dns_get_mx", "getmxrr",
		// Make what leads out of the folder.
		"symlink", "link", "posix_mkfifo", "posix_mknod"};
	// error_log() stays, as scripts write to stderr with it; it can send mail too, and this program sends none.
	const std::string NO_MAIL = "sendmail_path=/bin/false";

	// The text as a value of php's settings. Without the quotes and backslashes a " in it ends the settings there, and
	// php leaves out all that come after it; ${NAME} would be a variable's value.
	std::string quotedSetting(const std::string& value) {
		std::string quoted = "\"";
		for(const char byte : value) {
			if(byte == '\\' || byte == '"' || byte == '$') quoted += '\\';
			quoted += byte;
		}
		return quoted + "\"";
	}
}

Strings phpSandbox::options(const std::string& folder, long long seconds) {
	Strings options = {"-n"};
	for(const std::string& setting : {std::string("display_errors=1"), "max_execution_time=" + std::to_string(seconds),
		"disable_functions=" + text::join(",", DISABLED_FUNCTIONS), NO_MAIL,
		std::string("allow_url_fopen=0"), std::string("allow_url_include=0"), std::string("memory_limit=64M"),
		std::string("ffi.enable=0"), std::string("zend.assertions=-1"), std::string("error_reporting=32767"),
		"open_basedir=" + quotedSetting(folder)}) {
		options.insert(options.end(), {"-d", setting});
	}
	return options;
}

std::string phpSandbox::problemWith(const std::string& folder) {
	if(!text::contains(folder, ":")) return "";
	return "PHP cannot be held to " + folder + ", as its open_basedir takes a colon for the end of a folder's name";
}
