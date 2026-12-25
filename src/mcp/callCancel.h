#pragma once

// Whether the client has taken back the call that is being answered. What a call has running then is stopped from
// outside; the call itself asks here before it starts anything more.
namespace callCancel {
	// A new call, which nobody has taken back.
	void reset();
	void ask();
	bool isAsked();
	// Fails the call when it was taken back.
	void stopIfAsked();
	// Ends early when the call is taken back.
	void sleep(double seconds);
}
