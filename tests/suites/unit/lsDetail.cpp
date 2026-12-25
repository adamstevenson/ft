// ft ls --detail: modes, owner, whether you can write, and links.
#include "regex.h"
#include "testCase.h"

#include <grp.h>
#include <pwd.h>
#include <unistd.h>

namespace {
	void detail(testCase& test) {
		const struct passwd* user = ::getpwuid(::geteuid());
		const struct group* group = ::getgrgid(::getegid());
		if(user == nullptr || group == nullptr) test.stop("the user running this test, or its group, has no name");
		const std::string owner = std::string(user->pw_name) + ":" + group->gr_name;
		test.write("attr/open.txt", "hello\n", 0644);
		test.write("attr/locked.txt", "keep\n", 0444);
		test.makeLink("open.txt", "attr/link.txt");
		test.makeLink("gone.txt", "attr/dangling.txt");
		const programAnswer run = test.ft({"--relative-to", test.folder(), "ls", "--detail", test.pathOf("attr")},
			{.folder = "/"});
		test.check("ls --detail shows permissions as letters and octal, the owner and that you can write it",
			regex::matches("~rw-r--r-- 644  " + regex::quoted(owner) + "  writable\\s+attr/open\\.txt$~m", run.output),
			run.all());
		test.check("ls --detail says when you cannot write a file",
			regex::matches("~r--r--r-- 444  \\S+  not writable\\s+attr/locked\\.txt$~m", run.output), run.output);
		test.check("ls --detail names a symlink target", regex::matches("~  attr/link\\.txt -> open\\.txt$~m", run.output),
			run.output);
		test.check("ls --detail marks a broken symlink",
			regex::matches("~  attr/dangling\\.txt -> gone\\.txt \\(broken\\)$~m", run.output), run.output);
		test.check("ls --detail keeps the totals line", text::startsWith(run.output,
			"2 regular files, 2 symlinks (1 broken) not counted as files, 11 bytes"), run.output);
		const programAnswer plain = test.ft({"ls", "attr"});
		test.check("ls without --detail shows no permissions", !plain.says("rw-r--r--"), plain.output);
	}

	const testGroup GROUP("unit", {{"ls detail", detail}});
}
