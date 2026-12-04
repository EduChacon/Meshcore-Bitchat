#pragma once

#include <stddef.h>
#include <stdint.h>

namespace bitchat
{

// Passkey entry gives away about one bit of a fixed passkey with every failed attempt, so a device that fails
// again and again could work the PIN out in some twenty tries. After three failures pairing pauses for ten minutes
// (a passkey nobody knows stands in for the PIN), and after six since the radio started it stays closed until a
// restart. A pairing given the stand-in reveals nothing about the PIN: it is not counted, so the owner who types the
// right PIN during a pause loses nothing, and one that succeeds with it (someone guessed it) is not kept. Devices
// already paired reconnect as before; a pairing with the PIN that succeeds clears the count. Every link counts: a
// device holding one link cannot pair on another uncounted. The count is not kept across a restart.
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
    // encrypted when the PIN is asked is marked, with whether the PIN or the stand-in was given: one of them is
    // pairing. A link given the PIN once keeps that mark until its encryption ends (a later stand-in for another
    // link cannot hide a guess at the PIN). Every encryption that ends without the PIN counts as a failed pairing,
    // however long it took (each step of a pairing may take 30 s, and there are twenty of them), except on a link
    // given only the stand-in; only a link given the PIN that ends with it clears the count, so a bonded phone
    // coming back clears nothing. (NimBLE raises no event for a phone whose bond this radio no longer has: it is
    // not counted.)
    void pinAsked(uint16_t link, bool standIn)
    {
        for (auto &mark : asking)
            if (mark.link == link) {
                mark.pin = mark.pin || !standIn;
                return;
            }
        for (auto &mark : asking)
            if (mark.link == NO_LINK) {
                mark = {link, !standIn};
                return;
            }
        // More links than places: the oldest mark goes, which can only keep a success from clearing the count.
        for (size_t i = 0; i + 1 < LINKS; ++i)
            asking[i] = asking[i + 1];
        asking[LINKS - 1] = {link, !standIn};
    }
    void linkClosed(uint16_t link) { unmark(link); }
    // Whether the link may stay: encrypted with the PIN, or a bonded phone encrypting again. Not one paired with
    // the stand-in.
    bool encryptionEnded(uint32_t now, uint16_t link, bool encrypted, bool authenticated)
    {
        const Mark mark = unmark(link);
        if (encrypted && authenticated) {
            if (mark.link == NO_LINK)
                return true;
            if (mark.pin)
                succeeded();
            return mark.pin;
        }
        if (mark.link == NO_LINK || mark.pin)
            failed(now);
        return false;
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
    struct Mark {
        uint16_t link;
        // The PIN was given on it (else only the stand-in).
        bool pin;
    };
    Mark unmark(uint16_t link)
    {
        Mark found{NO_LINK, false};
        for (auto &mark : asking)
            if (mark.link == link) {
                found = mark;
                mark = {NO_LINK, false};
            }
        return found;
    }
    uint32_t closedAt = 0;
    Mark asking[LINKS] = {{NO_LINK, false}, {NO_LINK, false}, {NO_LINK, false}, {NO_LINK, false}};
    uint8_t failures = 0;
    bool closed = false;
};

} // namespace bitchat
