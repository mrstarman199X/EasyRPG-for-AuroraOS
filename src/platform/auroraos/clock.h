/* AuroraOS SDK clock adapter. */
#ifndef EP_PLATFORM_AURORAOS_CLOCK_H
#define EP_PLATFORM_AURORAOS_CLOCK_H

#include <chrono>
#include <cstdint>
#include <stdint.h>

/*
 * Keep aurora_app.h out of this widely included header: its Screen enum
 * collides with EasyRPG's Screen class. These are the only SDK entry points
 * needed by the clock adapter.
 */
extern "C" {
uint64_t sys_micros(void);
void sys_sleep(uint32_t ms);
}

struct AuroraClock {
    using rep = int64_t;
    using period = std::micro;
    using duration = std::chrono::duration<rep, period>;
    using time_point = std::chrono::time_point<AuroraClock, duration>;
    static constexpr bool is_steady = true;
    static time_point now() {
        return time_point(duration(static_cast<rep>(sys_micros())));
    }
    template <typename R, typename P>
    static void SleepFor(std::chrono::duration<R, P> dt) {
        const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(dt);
        if (ms.count() > 0) sys_sleep(static_cast<uint32_t>(ms.count()));
    }
    static constexpr const char* Name() { return "AuroraClock"; }
};
#endif
