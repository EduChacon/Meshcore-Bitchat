#pragma once

#include "BridgeCodec.h"
#include "BridgeCompat.h"
#include <algorithm>
#include <array>
#include <cstring>

// People the bridge knows at once; a board short of memory can ask for fewer.
#ifndef BITCHAT_PEER_ENTRIES
#define BITCHAT_PEER_ENTRIES 24
#endif

namespace bitchat
{

template <typename T, size_t Capacity> class BoundedQueue
{
  public:
    bool push(const T &value)
    {
        if (count == Capacity)
            return false;
        entries[(head + count) % Capacity] = value;
        ++count;
        return true;
    }
    T *front() { return count ? &entries[head] : nullptr; }
    void pop()
    {
        if (count) {
            head = (head + 1) % Capacity;
            --count;
        }
    }
    size_t size() const { return count; }
    static constexpr size_t capacity() { return Capacity; }
    void clear() { head = count = 0; }

  private:
    std::array<T, Capacity> entries{};
    size_t head = 0;
    size_t count = 0;
};

class RateGate
{
  public:
    bool admit(uint32_t now, uint32_t interval)
    {
        if (used && Throttle::isWithinTimespanMsAt(last, interval, now))
            return false;
        used = true;
        last = now;
        return true;
    }
    // The interval counts from `now` instead of from the last admission.
    void restart(uint32_t now)
    {
        used = true;
        last = now;
    }

  private:
    uint32_t last = 0;
    bool used = false;
};

// Token bucket: a short burst, then one admission per refill interval.
class RateBucket
{
  public:
    bool admit(uint32_t now, uint8_t burst, uint32_t refillMs)
    {
        const uint32_t gained = used ? (now - last) / refillMs : burst;
        if (gained) {
            tokens = uint8_t(std::min<uint32_t>(burst, tokens + gained));
            last = (used && tokens < burst) ? last + gained * refillMs : now;
            used = true;
        }
        if (!tokens)
            return false;
        --tokens;
        return true;
    }

  private:
    uint32_t last = 0;
    uint8_t tokens = 0;
    bool used = false;
};

// A frame is fresh up to FRESHNESS_MS either side of the clock: one stamped ahead stays acceptable for twice that,
// so the bridge remembers it as long.
constexpr uint32_t DEDUP_MS = uint32_t(2 * FRESHNESS_MS + 5000);

template <size_t Capacity> class DedupCache
{
  public:
    bool contains(const Digest &digest, uint32_t now, uint32_t lifetime) const
    {
        for (const auto &entry : entries)
            if (entry.used && entry.digest == digest && Throttle::isWithinTimespanMsAt(entry.at, lifetime, now))
                return true;
        return false;
    }
    // A full cache gives up its oldest entry: refusing instead would let a flood of fresh frames stop the bridge
    // (its own packets need an entry too). An evicted entry only lets a late copy through once more.
    Result insert(const Digest &digest, uint32_t now, uint32_t lifetime)
    {
        if (contains(digest, now, lifetime))
            return Result::Duplicate;
        Entry *slot = nullptr;
        for (auto &entry : entries) {
            if (!entry.used || !Throttle::isWithinTimespanMsAt(entry.at, lifetime, now)) {
                slot = &entry;
                break;
            }
            if (!slot || int32_t(entry.at - slot->at) < 0)
                slot = &entry;
        }
        *slot = {digest, now, true};
        return Result::Ok;
    }

  private:
    struct Entry {
        Digest digest{};
        uint32_t at = 0;
        bool used = false;
    };
    std::array<Entry, Capacity> entries{};
};

struct Peer {
    PeerId id{};
    Announcement announcement{};
    uint32_t seenAt = 0;
    bool used = false;
    // Known through another bridge's LoRa tunnel, not heard here directly: its private packets go over LoRa.
    bool remote = false;
    // When it last announced itself directly to this radio, and when that announce last went over LoRa.
    uint32_t localAt = 0, tunneledAt = 0;
    // When it last announced itself directly, for its keys: kept when it gives way on its link number (localAt is
    // then cleared), as it may be the phone that just left.
    uint32_t heldAt = 0;
    // Its announce waits to go over LoRa: as a routine presence, or urgently ahead of its private packets.
    bool presenceQueued = false, announceQueued = false;
    // When its last private packet crossed the tunnel, either way: a phone in a chat goes first at the fast rhythm.
    uint32_t chattedAt = 0;
    // The Bluetooth link it announced itself on directly: only its own packets from there go over LoRa.
    uint16_t link = 0xffff;
    // When it last announced itself directly on that link (not cleared after minutes, as a phone connected all
    // along keeps it; only after a day, so the time cannot come round again).
    uint32_t linkAt = 0;
    // It wrote to a LoRa contact through this bridge lately (a thread holds it): its place is not given to another,
    // so that a name meant for it is still told from the names that look like it.
    bool wrote = false;
    // Its private packets over LoRa: a burst, then one every two seconds.
    RateBucket frames;
    RateGate traffic;
    RateBucket lora;
    RateGate presence;
};

class PeerTable
{
  public:
    static constexpr size_t CAPACITY = BITCHAT_PEER_ENTRIES;
    static constexpr uint32_t STALE_MS = 300000;
    // Phones known from LoRa (another bridge's tunnel, a payment) take at most this many places.
    static constexpr size_t REMOTE_LIMIT = 6;
    // A phone heard directly in this time keeps its keys against an announce that does not come over its link.
    static constexpr uint32_t DIRECT_MS = 180000;
    // Identities one Bluetooth connection may hold as phones heard directly, and one link number in all within
    // DIRECT_MS (a number is reused once a phone leaves, and a device may connect again and again).
    static constexpr size_t LINK_LIMIT = 2, LINK_RECENT = 4;
    // `link`: the Bluetooth link a phone announced itself on directly, else NO_LINK (LoRa, relayed by phones);
    // `openedAt`: millis() when the connection on it opened (0: unknown). `direct`, when given: whether the phone
    // counts as heard directly on that link (beyond the limits it is kept as if relayed).
    Result announce(Crypto &crypto, Bytes frame, uint64_t nowUtc, uint32_t now, Peer *&peer, uint16_t link = 0xffff,
                    uint32_t openedAt = 0, bool *direct = nullptr);
    Result authenticate(Crypto &crypto, Bytes frame, uint64_t nowUtc, uint32_t now, Peer *&peer, uint16_t link = 0xffff,
                        uint32_t openedAt = 0, bool *direct = nullptr);
    Peer *find(const PeerId &id);
    // Every slot, used or not, for a walk over the table.
    Peer &slot(size_t index) { return entries[index]; }
    // Phones known only through another bridge's tunnel: few, so they never crowd out the phones here.
    size_t remoteCount() const;
    // The place of the phone known from LoRa heard longest ago, never `keep`'s.
    void dropOldestRemote(const Peer *keep = nullptr);
    size_t size() const;
    // Whether another phone goes by the same name as the bridge shows names, letter case aside: then the label
    // adds the start of the ID. Two names that differ only in what a label leaves out, or past its length, count
    // as the same, so the name a contact is asked to answer to never leads to another phone.
    bool nicknameShared(const Peer &peer) const;
    static constexpr size_t SHOWN_LIMIT = 25;

  private:
    std::array<Peer, CAPACITY> entries{};
};

class BleReassembly
{
  public:
    Result accept(const Packet &fragment, uint32_t now, Frame &output);
    void expire(uint32_t now);
    static constexpr size_t CAPACITY = 3;
    static constexpr size_t MAX_FRAGMENTS = 32;

    bool empty() const
    {
        return std::none_of(entries.begin(), entries.end(), [](const auto &entry) { return entry.used; });
    }

  private:
    struct Assembly {
        PeerId sender{};
        PeerId id{};
        uint64_t timestamp = 0;
        uint32_t started = 0;
        uint16_t count = 0;
        uint8_t originalType = 0;
        uint8_t minimumTtl = 0;
        bool used = false;
        std::array<uint16_t, MAX_FRAGMENTS> sizes{};
        std::array<uint16_t, MAX_FRAGMENTS> offsets{};
        std::array<uint8_t, MAX_FRAME> bytes{};
        size_t occupied = 0;
    };
    std::array<Assembly, CAPACITY> entries{};
};

} // namespace bitchat
