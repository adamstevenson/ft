#include "mountTable.h"

#include "fail.h"
#include "files.h"
#include "fileTree.h"
#include "regex.h"
#include "text.h"

namespace {
	const Strings PSEUDO_TYPES = {"proc", "sysfs", "devpts", "devtmpfs", "cgroup", "cgroup2", "mqueue",
		"securityfs", "debugfs", "tracefs",
		"pstore", "bpf", "configfs", "fusectl", "hugetlbfs", "autofs", "binfmt_misc", "nsfs",
		"rpc_pipefs", "selinuxfs", "efivarfs"};
	const std::string KERNEL_TREES = "~^/(proc|sys)(/|$)~";
	const std::string OCTAL_ESCAPE = "~\\\\([0-7]{3})~";

	// /proc/mounts writes a space in a mount point as \040, a tab as \011 and so on.
	std::string unescaped(const std::string& field) {
		if(!text::contains(field, "\\")) return field;
		return regex::replaceEach(OCTAL_ESCAPE, [](const regex::match& octal) {
			return std::string(1, static_cast<char>(std::stoi(octal[1], nullptr, 8)));
		}, field);
	}
}

std::vector<mountTable::mount> mountTable::all() {
	const std::optional<std::string> table = files::read("/proc/mounts");
	if(!table) fail("cannot read /proc/mounts, which lists the mounted filesystems");
	std::vector<mount> mounts;
	for(const std::string& line : text::split("\n", *table)) {
		const Strings fields = text::split(" ", line);
		if(fields.size() < 3) continue;
		mounts.push_back({unescaped(fields[0]), unescaped(fields[1]), fields[2]});
	}
	return mounts;
}

std::vector<mountTable::mount> mountTable::real() {
	std::vector<mount> mounts = all();
	std::erase_if(mounts, [](const mount& listed) {
		return text::isOneOf(listed.type, PSEUDO_TYPES) || regex::matches(KERNEL_TREES, listed.point);
	});
	return mounts;
}

mountTable::mount mountTable::holding(const std::string& path) {
	std::string resolved = files::resolved(path).value_or("");
	if(resolved.empty()) resolved = fileTree::located(path);
	mount holder;
	std::size_t deepest = 0;
	for(const mount& candidate : all()) {
		const bool holdsPath = files::isAtOrInside(resolved, candidate.point);
		if(!holdsPath || candidate.point.size() < deepest) continue;
		holder = candidate;
		deepest = candidate.point.size();
	}
	return holder;
}
