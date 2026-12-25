#pragma once
#include "byteStream.h"
#include "temporaryFile.h"
#include "text.h"

#include <string>
#include <sys/types.h>

// What another program prints, read as it comes. It is started without a shell. Its complaints go to a file, so a full
// pipe of them never stalls it.
class programStream : public byteStream {
public:
	explicit programStream(const Strings& command);
	programStream(const programStream&) = delete;
	programStream& operator=(const programStream&) = delete;
	~programStream() override;

	// Its exit code. Reads to the end first, so the program finishes instead of dying on a closed pipe.
	int finish();
	// Its complaints.
	std::string said() const;

protected:
	long long fill(char* into, std::size_t size) override;

private:
	temporaryFile complaints;
	// -1 once it has ended.
	pid_t program = -1;
	// The end of the pipe it prints into.
	int printed = -1;

	// Its exit code. The pipe is closed first, so a program that still prints ends as well.
	int end();
};
