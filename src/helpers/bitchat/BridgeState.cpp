#include "BridgeState.h"
#include "BridgeText.h"

namespace bitchat
{

Peer *PeerTable::find(const PeerId &id)
{
    for (auto &entry : entries)
        if (entry.used && entry.id == id)
            return &entry;
    return nullptr;
}

size_t PeerTable::remoteCount() const
{
    size_t count = 0;
    for (const auto &entry : entries)
        count += entry.used && entry.remote;
    return count;
}

// The remote phone heard longest ago gives up its place; not one that wrote to a LoRa contact lately (Peer::wrote),
// so the few kept over the limit are at most one for each thread.
void PeerTable::dropOldestRemote(const Peer *keep)
{
    Peer *oldest = nullptr;
    for (auto &entry : entries)
        if (entry.used && entry.remote && !entry.wrote && &entry != keep &&
            (!oldest || int32_t(entry.seenAt - oldest->seenAt) < 0))
            oldest = &entry;
    if (oldest)
        *oldest = {};
}

size_t PeerTable::size() const
{
    size_t count = 0;
    for (const auto &entry : entries)
        count += entry.used;
    return count;
}

// The name as the bridge shows it (see BitchatBridge::peerLabel): brackets, colons and control characters left
// out, cut to SHOWN_LIMIT bytes.
static size_t shownName(const Peer &peer, char *out)
{
    const auto &nick = peer.announcement.nickname;
    return cleanLabel({reinterpret_cast<const uint8_t *>(nick.data()), strnlen(nick.data(), nick.size())}, out,
                      PeerTable::SHOWN_LIMIT + 1);
}

bool PeerTable::nicknameShared(const Peer &peer) const
{
    char mine[SHOWN_LIMIT + 1], theirs[SHOWN_LIMIT + 1];
    const size_t n = shownName(peer, mine);
    const auto lower = [](char c) { return c >= 'A' && c <= 'Z' ? char(c + 32) : c; };
    for (const auto &entry : entries) {
        if (!entry.used || &entry == &peer)
            continue;
        if (entry.announcement.nickname == peer.announcement.nickname)
            return true;
        if (n && shownName(entry, theirs) == n && std::equal(mine, mine + n, theirs, [&](char a, char b) {
                return lower(a) == lower(b);
            }))
            return true;
    }
    return false;
}

Result PeerTable::announce(Crypto &crypto, Bytes frame, uint64_t nowUtc, uint32_t now, Peer *&peer, uint16_t link,
                           uint32_t openedAt, bool *direct)
{
    peer = nullptr;
    if (direct)
        *direct = false;
    Packet p;
    Result result = decode(frame, p);
    if (result != Result::Ok)
        return result;
    if (nowUtc == 0)
        return Result::NoClock;
    if (!fresh(p.timestamp, nowUtc))
        return Result::Expired;
    if (p.type != 1 || p.addressed() || p.compressed() || p.replay() || !p.signedPacket())
        return Result::Policy;
    Announcement announcement;
    result = decodeAnnouncement(p.payload, announcement);
    if (result != Result::Ok)
        return result;
    Digest identity;
    crypto.hash({announcement.noiseKey.data(), announcement.noiseKey.size()}, identity);
    if (!std::equal(p.sender.begin(), p.sender.end(), identity.begin()))
        return Result::Unauthenticated;
    Peer *existing = find(p.sender);
    Frame canonical;
    result = signingBytes(frame, canonical);
    if (result != Result::Ok || !crypto.verify(canonical.bytes(), p.signature, announcement.signingKey.data()))
        return Result::Unauthenticated;
    // The ID comes from the public noise key, so anyone may announce it with a signing key of their own. A phone
    // heard here directly in the last minutes keeps its keys against every other announce, over any link (a link
    // number is reused once a phone leaves), LoRa or relays: no one takes the place, and the name, of a phone that
    // is here. Once that phone has been silent for those minutes, the place goes to the latest valid announce, so
    // a device that took an ID first does not lock the real phone out for longer than it stays. A phone that wrote
    // to a LoRa contact lately (Peer::wrote) keeps its keys too: its name is what tells the answers meant for it.
    // (Its own as a rule: only a phone whose latest direct announce came on its private chat's own connection
    // writes. "Direct" is the hop count, which is not signed: a device on the phone's way here can pass for it.)
    // (Private chats stay safe either way: they prove the noise key itself.)
    if (existing && (existing->announcement.signingKey != announcement.signingKey ||
                     existing->announcement.noiseKey != announcement.noiseKey)) {
        if ((existing->heldAt && now - existing->heldAt < DIRECT_MS) || existing->wrote)
            return Result::Unauthenticated;
        *existing = {};
    }
    const auto here = [now](const Peer &entry) { return entry.used && entry.localAt && now - entry.localAt < DIRECT_MS; };
    // One Bluetooth link is one phone. A connection holds at most LINK_LIMIT identities heard directly, and a link
    // number at most LINK_RECENT in all within DIRECT_MS: a number is reused once a phone leaves, and a device may
    // connect again and again, each time with new identities and its old ones (an old one counts as a new one on
    // the new connection). Beyond LINK_LIMIT an identity is kept as if relayed: it takes no place a phone here
    // would get. When the number holds LINK_RECENT, the newest from a connection before this one gives way: the phone
    // that comes is not kept out by those identities, and a device that comes back again and again gives up its own
    // places before those of the phones that left earlier. The one that gives way keeps its keys for the rest of those
    // minutes while it keeps its place (heldAt: it may be the phone that just left); no longer here, it may lose that
    // place to a phone announcing itself directly when the table is full, or to any announce once it is announced
    // again over the tunnel.
    bool onLink = link != 0xffff;
    Peer *givesWay = nullptr;
    if (onLink) {
        size_t recent = 0, current = 0;
        for (auto &entry : entries)
            if (&entry != existing && here(entry) && entry.link == link) {
                ++recent;
                // (ages, not times: a connection may stay open for weeks)
                if (!openedAt || uint32_t(now - entry.localAt) <= uint32_t(now - openedAt))
                    ++current;
                else if (!givesWay || uint32_t(now - entry.localAt) < uint32_t(now - givesWay->localAt))
                    givesWay = &entry;
            }
        if (current >= LINK_LIMIT || recent < LINK_RECENT)
            givesWay = nullptr;
        onLink = current < LINK_LIMIT && (recent < LINK_RECENT || givesWay);
    }
    if (direct)
        *direct = onLink;
    if (!existing) {
        for (auto &entry : entries)
            if (!entry.used) {
                existing = &entry;
                break;
            }
    }
    if (!existing) {
        // Phones announce every few seconds: only a peer silent for minutes gives up its slot. A phone that wrote
        // to a LoRa contact lately keeps it (a thread holds it, and there are few).
        uint32_t oldest = STALE_MS - 1;
        for (auto &entry : entries)
            if (!entry.wrote && now - entry.seenAt > oldest) {
                oldest = now - entry.seenAt;
                existing = &entry;
            }
        // Else the place of a phone known only from LoRa, the one heard longest ago: a phone here comes first.
        if (!existing)
            for (auto &entry : entries)
                if (entry.used && entry.remote && !entry.wrote && (!existing || int32_t(entry.seenAt - existing->seenAt) < 0))
                    existing = &entry;
        // A phone announcing itself directly also takes the place of one only relayed by other phones (anyone can
        // relay announces of made-up identities), the one heard longest ago.
        if (!existing && onLink)
            for (auto &entry : entries)
                if (entry.used && !here(entry) && !entry.wrote && (!existing || int32_t(entry.seenAt - existing->seenAt) < 0))
                    existing = &entry;
        if (existing)
            *existing = {};
    }
    if (!existing) {
        if (direct)
            *direct = false;
        return Result::Full;
    }
    if (givesWay && givesWay != existing)
        givesWay->localAt = 0;
    existing->used = true;
    existing->id = p.sender;
    existing->announcement = announcement;
    existing->seenAt = now;
    peer = existing;
    return Result::Ok;
}

Result PeerTable::authenticate(Crypto &crypto, Bytes frame, uint64_t nowUtc, uint32_t now, Peer *&peer, uint16_t link,
                               uint32_t openedAt, bool *direct)
{
    if (direct)
        *direct = false;
    peer = nullptr;
    Packet p;
    const Result result = decode(frame, p);
    if (result != Result::Ok)
        return result;
    if (p.type == 1)
        return announce(crypto, frame, nowUtc, now, peer, link, openedAt, direct);
    if (nowUtc == 0)
        return Result::NoClock;
    if (!fresh(p.timestamp, nowUtc))
        return Result::Expired;
    if (p.replay())
        return Result::Policy;
    peer = find(p.sender);
    if (!peer)
        return Result::Unauthenticated;
    if (p.signedPacket()) {
        Frame canonical;
        if (signingBytes(frame, canonical) != Result::Ok ||
            !crypto.verify(canonical.bytes(), p.signature, peer->announcement.signingKey.data()))
            return Result::Unauthenticated;
    } else if (p.type != 0x10 && p.type != 0x11 && p.type != 0x04 && p.type != 0x25) {
        return Result::Unauthenticated;
    }
    // Unsigned types cannot prove their sender, so only signed traffic keeps a slot alive.
    if (p.signedPacket())
        peer->seenAt = now;
    return Result::Ok;
}

void BleReassembly::expire(uint32_t now)
{
    for (auto &entry : entries)
        if (entry.used && !Throttle::isWithinTimespanMsAt(entry.started, 30000, now))
            entry.used = false;
}

Result BleReassembly::accept(const Packet &p, uint32_t now, Frame &output)
{
    if (p.type != 0x20 || p.compressed() || p.replay() || p.payload.size <= 13 || p.ttl == 0)
        return Result::Policy;
    const auto *header = p.payload.data;
    const size_t index = read16(header + 8);
    const size_t count = read16(header + 10);
    const size_t length = p.payload.size - 13;
    if (!count || count > MAX_FRAGMENTS || index >= count || length > MAX_FRAME || header[12] == 0x20 || header[12] == 0x21)
        return Result::Oversize;
    PeerId id;
    std::copy_n(header, 8, id.begin());
    expire(now);
    Assembly *assembly = nullptr;
    for (auto &entry : entries)
        if (entry.used && entry.sender == p.sender && entry.id == id) {
            assembly = &entry;
            break;
        }
    if (!assembly) {
        for (auto &entry : entries)
            if (!entry.used) {
                entry = {};
                entry.used = true;
                entry.sender = p.sender;
                entry.id = id;
                entry.timestamp = p.timestamp;
                entry.started = now;
                entry.count = uint16_t(count);
                entry.originalType = header[12];
                entry.minimumTtl = p.ttl;
                assembly = &entry;
                break;
            }
    }
    if (!assembly)
        return Result::Full;
    auto &a = *assembly;
    if (a.count != count || a.originalType != header[12] || a.timestamp != p.timestamp) {
        a.used = false;
        return Result::Malformed;
    }
    a.minimumTtl = std::min(a.minimumTtl, p.ttl);
    if (a.sizes[index]) {
        if (a.sizes[index] != length || std::memcmp(a.bytes.data() + a.offsets[index], header + 13, length) != 0) {
            a.used = false;
            return Result::Malformed;
        }
        return Result::Duplicate;
    }
    if (length > a.bytes.size() - a.occupied) {
        a.used = false;
        return Result::Oversize;
    }
    a.offsets[index] = uint16_t(a.occupied);
    a.sizes[index] = uint16_t(length);
    std::memcpy(a.bytes.data() + a.occupied, header + 13, length);
    a.occupied += length;
    for (size_t i = 0; i < count; ++i)
        if (a.sizes[i] == 0)
            return Result::Incomplete;
    size_t offset = 0;
    for (size_t i = 0; i < count; ++i) {
        std::memcpy(output.data.data() + offset, a.bytes.data() + a.offsets[i], a.sizes[i]);
        offset += a.sizes[i];
    }
    output.size = offset;
    a.used = false;
    Packet original;
    const Result result = decode(output.bytes(), original);
    if (result != Result::Ok)
        return result;
    if (original.sender != p.sender || original.type != a.originalType || original.timestamp != p.timestamp)
        return Result::Malformed;
    output.data[2] = std::min(original.ttl, a.minimumTtl);
    return Result::Ok;
}

} // namespace bitchat
