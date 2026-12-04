#pragma once

#include <stddef.h>
#include <stdint.h>

namespace bitchat
{

// Passkey entry gives away about one bit of a fixed passkey with every failed attempt, so a device that fails
// again and again could work the PIN out in some twenty tries. After three failures pairing pauses for ten minutes
// (a passkey nobody knows stands in for the PIN), and after six since the radio started it stays closed until a
// restart. Devices already paired reconnect as before; a pairing with the PIN that succeeds clears the count. Every
// link counts: a device holding one link cannot pair on another uncounted.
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
    // ESP32 (NimBLE) reports the end of encryption the same way for a pairing and for a bonded phone that only
    // encrypts again, and names no link when it asks for the PIN (onPassKeyRequest()). So every link not yet
    // encrypted when the PIN is asked is marked: one of them is pairing. Every encryption that ends without the PIN
    // counts as a failed pairing, however long it took (each step of a pairing may take 30 s, and there are twenty
    // of them); only a marked link that ends with the PIN clears the count, so a bonded phone coming back clears
    // nothing. (NimBLE raises no event for a phone whose bond this radio no longer has: it is not counted.)
    void pinAsked(uint16_t link)
    {
        for (auto &marked : asking)
            if (marked == link)
                return;
        for (auto &marked : asking)
            if (marked == NO_LINK) {
                marked = link;
                return;
            }
        // More links than places: the oldest mark goes, which can only keep a success from clearing the count.
        for (size_t i = 0; i + 1 < LINKS; ++i)
            asking[i] = asking[i + 1];
        asking[LINKS - 1] = link;
    }
    void linkClosed(uint16_t link) { unmark(link); }
    void encryptionEnded(uint32_t now, uint16_t link, bool encrypted, bool authenticated)
    {
        const bool asked = unmark(link);
        if (encrypted && authenticated) {
            if (asked)
                succeeded();
        } else {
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
    static constexpr uint16_t NO_LINK = 0xffff;
    static constexpr size_t LINKS = 4;
    bool unmark(uint16_t link)
    {
        bool found = false;
        for (auto &marked : asking)
            if (marked == link) {
                marked = NO_LINK;
                found = true;
            }
        return found;
    }
    uint32_t closedAt = 0;
    uint16_t asking[LINKS] = {NO_LINK, NO_LINK, NO_LINK, NO_LINK};
    uint8_t failures = 0;
    bool closed = false;
};

} // namespace bitchat
