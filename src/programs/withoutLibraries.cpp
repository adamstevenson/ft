// What src/full defines, for the programs built without libcurl and libzip.
#include "archiveReader.h"
#include "fail.h"
#include "files.h"
#include "ftApp.h"
#include "fullProgram.h"
#include "httpClient.h"
#include "process.h"

namespace {
	[[noreturn]] void takeOver() {
		const std::string program = files::folderOf(process::ownPath()) + "/ft-full";
		process::become(program, ftApp::given());
		fail("this needs " + program + ", which could not be started: " + files::lastProblem());
	}
}

void fullProgram::require() {
	takeOver();
}

httpExchange httpClient::send(const httpRequest&) {
	takeOver();
}

std::string httpClient::linkedUrl(const std::string&, const std::string&) {
	takeOver();
}

std::unique_ptr<archiveReader> zipArchive::reader(const std::string&) {
	takeOver();
}

void zipArchive::write(const std::string&, const std::vector<archiveMember>&) {
	takeOver();
}
