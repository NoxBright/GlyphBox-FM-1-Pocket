#pragma once

// Flush-to-zero for the audio thread (M5.B3). Filters, EQs, delays and chorus
// decay towards zero once the sound stops; on x86, numbers that small
// ("denormals") are many times slower to compute with, so a silent track could
// make the CPU spike. While a ScopedFlushDenormals lives, the current thread
// treats them as zero: on x86 the SSE FTZ and DAZ bits, on 64-bit ARM the FPCR
// FZ bit. The previous mode comes back when it ends.
//
// Engine::process holds one for each block, so live playback, export and tests
// all compute the same way.

#include <cstdint>

#if defined(_M_X64) || defined(__x86_64__) || defined(_M_IX86) || defined(__i386__)
#include <xmmintrin.h>
#define TRACKER_DENORMALS_SSE 1
#elif defined(__aarch64__)
#define TRACKER_DENORMALS_ARM64 1
#elif defined(_M_ARM64)
#include <intrin.h>
#define TRACKER_DENORMALS_MSVC_ARM64 1
#endif

namespace tracker::engine {

class ScopedFlushDenormals {
public:
    ScopedFlushDenormals() noexcept
    {
#if defined(TRACKER_DENORMALS_SSE)
        saved_ = _mm_getcsr();
        _mm_setcsr(static_cast<unsigned>(saved_) | kFtzDaz);
#elif defined(TRACKER_DENORMALS_ARM64)
        std::uint64_t fpcr = 0;
        __asm__ __volatile__("mrs %0, fpcr" : "=r"(fpcr));
        saved_ = fpcr;
        __asm__ __volatile__("msr fpcr, %0" : : "r"(fpcr | kFz));
#elif defined(TRACKER_DENORMALS_MSVC_ARM64)
        saved_ = static_cast<std::uint64_t>(_ReadStatusReg(ARM64_FPCR)); // MSVC has no inline asm on ARM64
        _WriteStatusReg(ARM64_FPCR, static_cast<__int64>(saved_ | kFz));
#endif
    }
    ~ScopedFlushDenormals()
    {
#if defined(TRACKER_DENORMALS_SSE)
        _mm_setcsr(static_cast<unsigned>(saved_));
#elif defined(TRACKER_DENORMALS_ARM64)
        __asm__ __volatile__("msr fpcr, %0" : : "r"(saved_));
#elif defined(TRACKER_DENORMALS_MSVC_ARM64)
        _WriteStatusReg(ARM64_FPCR, static_cast<__int64>(saved_));
#endif
    }
    ScopedFlushDenormals(const ScopedFlushDenormals&) = delete;
    ScopedFlushDenormals& operator=(const ScopedFlushDenormals&) = delete;

private:
    static constexpr std::uint64_t kFtzDaz = 0x8040; // MXCSR: flush to zero (bit 15), denormals are zero (bit 6)
    static constexpr std::uint64_t kFz = 1ull << 24; // FPCR: flush to zero
    std::uint64_t saved_ = 0;
};

} // namespace tracker::engine
