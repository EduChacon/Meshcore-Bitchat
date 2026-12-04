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
    // Each step of a pairing has 30 s (Bluetooth's security manager timeout): the PIN asked is that recent.
    static constexpr uint32_t ASK_MS = 60000;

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
    // ESP32 (NimBLE) reports the end of encryption the same way for a pairing, for a bonded phone that only
    // encrypts again, and for one whose bond this radio no longer has. Only a pairing counts: one that asked for
    // the PIN (NimBLE asks for it through onPassKeyRequest()) a moment before, or one made without the PIN
    // (encrypted, not authenticated). A phone already paired neither clears the count nor adds to it.
    void pinAsked(uint32_t now)
    {
        asked = true;
        askedAt = now;
    }
    void encryptionEnded(uint32_t now, bool encrypted, bool authenticated)
    {
        const bool paired = asked && now - askedAt < ASK_MS;
        asked = false;
        if (encrypted && authenticated) {
            if (paired)
                succeeded();
        } else if (paired || encrypted) {
            failed(now);
        }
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
    uint32_t closedAt = 0, askedAt = 0;
    uint8_t failures = 0;
    bool closed = false, asked = false;
};

} // namespace bitchat
