// The setup of statics inside functions, under the lock that is held while a copy of this process is made. The compiler
// calls these around the first use of such a static. With those of the C++ runtime, a copy made while another thread
// sets one up would find it begun, and wait forever for a thread it does not have.
#include "process.h"

// Only where that lock is ready before any code runs. See process::sharedState().
#ifdef __GTHREAD_RECURSIVE_MUTEX_INIT

#include <atomic>
#include <cstdlib>
#include <cxxabi.h>
#include <string_view>
#include <unistd.h>

namespace {
	// Compiled code reads the first byte of a guard itself, and calls nothing once it is set. The second is ours.
	constexpr char DONE = 1;
	constexpr char BEGUN = 1;

	std::atomic_ref<char> doneByte(__cxxabiv1::__guard* guard) {
		return std::atomic_ref<char>(*reinterpret_cast<char*>(guard));
	}

	char& begunByte(__cxxabiv1::__guard* guard) {
		return reinterpret_cast<char*>(guard)[1];
	}

	// Only the thread that began it can come here, as it holds the lock.
	[[noreturn]] void endForOwnUse() {
		constexpr std::string_view REASON = "a static is used while it is set up\n";
		[[maybe_unused]] const ssize_t written = ::write(STDERR_FILENO, REASON.data(), REASON.size());
		std::abort();
	}
}

// 1 when the caller has to set it up. The lock is then held until one of the other two is called.
extern "C" int __cxxabiv1::__cxa_guard_acquire(__guard* guard) {
	process::sharedState().lock();
	if(doneByte(guard).load(std::memory_order_acquire) == DONE) {
		process::sharedState().unlock();
		return 0;
	}
	if(begunByte(guard) == BEGUN) endForOwnUse();
	begunByte(guard) = BEGUN;
	return 1;
}

extern "C" void __cxxabiv1::__cxa_guard_release(__guard* guard) noexcept {
	begunByte(guard) = 0;
	doneByte(guard).store(DONE, std::memory_order_release);
	process::sharedState().unlock();
}

// The setup failed; the next use tries again.
extern "C" void __cxxabiv1::__cxa_guard_abort(__guard* guard) noexcept {
	begunByte(guard) = 0;
	process::sharedState().unlock();
}

#endif
