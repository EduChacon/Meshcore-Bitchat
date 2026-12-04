#pragma once

#include <stdint.h>

namespace bitchat
{

// Passkey entry gives away about one bit of a fixed passkey with every failed attempt, so a device that fails
// again and again could work the PIN out in some twenty tries. After three failures pairing pauses for ten minutes
// (a passkey nobody knows stands in for the PIN), and after six since the radio started it stays closed until a
// restart. Devices already paired reconnect as before; a pairing with the PIN that succeeds clears the count.
class PairingGuard
{
  public:
    static constexpr uint8_t PAUSE_AFTER = 3, CLOSE_AFTER = 6;
    static constexpr uint32_t PAUSE_MS = 10UL * 60 * 1000;

    // A pairing failed (wrong PIN, or no PIN at all): whether pairing is closed from now.
    bool failed(uint32_t now)
    {
        if (failures < 255)
            ++failures;
        if (failures >= CLOSE_AFTER || failures % PAUSE_AFTER == 0) {
            closedAt = now;
            closed = true;
        }
        return closed;
    }
    void succeeded()
    {
        if (failures < CLOSE_AFTER)
            failures = 0;
    }
    // Whether pairing is closed at `now`; a pause that ran out opens it again.
    bool locked(uint32_t now)
    {
        if (closed && failures < CLOSE_AFTER && now - closedAt >= PAUSE_MS)
            closed = false;
        return closed;
    }
    uint8_t count() const { return failures; }

  private:
    uint32_t closedAt = 0;
    uint8_t failures = 0;
    bool closed = false;
};

} // namespace bitchat
