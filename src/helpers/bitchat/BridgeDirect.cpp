// Direct messages between a Bitchat phone and a LoRa contact of the radio, through the private chat with the bridge.
// "@Ana te encontro às 18h" in that chat goes to Ana as a direct message of this radio, marked with the phone's
// name, when Ana is one of the owner's favourites; Ana's answer comes back to the chat when it starts with "@nick".
// An answer without it is for the owner only: whoever wrote to Ana last must not read what she then writes to the
// owner. The bridge reads both: it is not end to end. The owner's app sees the answers, as any direct message to
// the radio.
#ifdef WITH_BITCHAT_BRIDGE
#include "BitchatBridge.h"
#include "BridgeDiagnostics.h"
#include <Arduino.h>
#include <algorithm>
#include <cstring>

using namespace bitchat;

// How the LoRa side's messages are marked in the chat; the Meshtastic bridge writes "MT".
static constexpr char FROM_LORA[] = "[MC %s] %.*s";
static constexpr char TO_LORA[] = "[Bitchat %s] %.*s";
static constexpr size_t TO_LORA_OVERHEAD = sizeof("[Bitchat ] ") - 1;
static constexpr char ANSWER_HINT[] = " (responda com @%s)";
static constexpr uint32_t MAIL_MS = 24UL * 3600 * 1000;
// A phone is taken as here when it announced itself directly this recently.
static constexpr uint32_t HERE_MS = 60000;
// A mail item sent and not acknowledged is sent again after this long.
static constexpr uint32_t RESEND_MS = 30000;
static constexpr size_t MAIL_PER_PHONE = 3, MAIL_PER_SENDER = 3;

static Bytes trimmedStart(Bytes text)
{
    while (text.size && (text.data[0] == ' ' || text.data[0] == ':')) {
        ++text.data;
        --text.size;
    }
    return text;
}

// Control characters and line breaks (U+0085, U+2028 and U+2029 too) become spaces, so a text cannot push its
// label out of sight.
static void flatten(char *text, size_t size)
{
    flattenLines(reinterpret_cast<uint8_t *>(text), size);
}

static uint32_t textHash(Bytes text)
{
    uint32_t hash = 2166136261u;
    for (size_t i = 0; i < text.size; ++i)
        hash = (hash ^ text.data[i]) * 16777619u;
    return hash;
}

// The first word, for telling the phone which name was not found.
static size_t firstWord(Bytes text, char *out, size_t capacity)
{
    size_t n = 0;
    while (n < text.size && text.data[n] != ' ' && text.data[n] != ':' && n + 1 < capacity)
        ++n;
    // never half a character
    while (n && n < text.size && (text.data[n] & 0xc0) == 0x80)
        --n;
    std::memcpy(out, text.data, n);
    out[n] = 0;
    flatten(out, n);
    return n;
}

// Whether `text` starts with `name` (letter case aside), then a space or ':'.
static bool startsWithName(Bytes text, const char *name, size_t n)
{
    if (!n || text.size <= n || (text.data[n] != ' ' && text.data[n] != ':'))
        return false;
    const auto lower = [](uint8_t c) { return c >= 'A' && c <= 'Z' ? uint8_t(c + 32) : c; };
    for (size_t k = 0; k < n; ++k)
        if (lower(text.data[k]) != lower(uint8_t(name[k])))
            return false;
    return true;
}

// The phone named at the start of `text`, in a message from the LoRa contact `contact` (letter case aside).
// "nick#1a2b", the label with the start of the peer ID, names that phone alone, whether or not another phone's name
// still looks the same. Else every phone whose name as shown (without the brackets, colons and control characters a
// label leaves out, cut to its length) or nickname as it is starts the text may be meant: "@Teca oi, tudo bem?" fits
// "Teca" and "Teca oi", "@Rosa Maria" fits two of that name and "Rosa". The longest name is the one, unless that
// leaves a doubt: of several with it, only the one that wrote to this contact through the bridge (in the last half
// hour); and nobody when a phone with a shorter name wrote, whether or not the longest did too (a phone named to
// catch answers gets none meant for a phone that wrote; a phone that wrote stays in the table meanwhile, see
// Peer::wrote), nor when several with the longest name wrote or none did. A nickname that ends like the ID mark
// names nobody as it is. Only a phone here, never one behind another bridge nor a bridge.
Peer *BitchatBridge::namedPhone(Bytes text, const uint8_t contact[8], size_t &consumed)
{
    Peer *marked = nullptr, *top = nullptr, *topWriter = nullptr;
    size_t markedSize = 0, topSize = 0, tops = 0, topWriters = 0;
    bool markedTwice = false, shorterWrote = false;
    char label[LABEL_LIMIT + 8];
    for (size_t i = 0; i < PeerTable::CAPACITY; ++i) {
        Peer &entry = runtime->peers->slot(i);
        if (!entry.used)
            continue;
        size_t n = peerLabel(entry, label, sizeof(label), true);
        if (startsWithName(text, label, n)) {
            markedTwice = marked != nullptr;
            marked = &entry;
            markedSize = n;
            continue;
        }
        // The name as shown, without the mark, and the nickname as it is.
        const auto &nick = entry.announcement.nickname;
        const size_t raw = strnlen(nick.data(), nick.size());
        n = cleanLabel({reinterpret_cast<const uint8_t *>(nick.data()), raw}, label,
                       std::min(sizeof(label), PeerTable::SHOWN_LIMIT + 1));
        if (endsLikeHint(label, n) || !startsWithName(text, label, n))
            n = 0;
        if (raw > n && !endsLikeHint(nick.data(), raw) && startsWithName(text, nick.data(), raw))
            n = raw;
        if (!n)
            continue;
        bool wrote = false;
        for (const auto &thread : runtime->threads)
            if (thread.used && thread.phone == entry.id && std::equal(thread.contact.begin(), thread.contact.end(), contact))
                wrote = true;
        if (n < topSize) {
            shorterWrote = shorterWrote || wrote;
            continue;
        }
        if (n > topSize) {
            shorterWrote = shorterWrote || topWriters;
            tops = topWriters = 0;
            topSize = n;
        }
        ++tops;
        top = &entry;
        if (wrote) {
            ++topWriters;
            topWriter = &entry;
        }
    }
    Peer *best = nullptr;
    size_t size = topSize;
    if (marked) {
        best = markedTwice ? nullptr : marked;
        size = markedSize;
    } else if (shorterWrote) {
        best = nullptr;
    } else if (topWriters) {
        best = topWriters == 1 ? topWriter : nullptr;
    } else if (tops == 1) {
        best = top;
    }
    if (!best || best->remote || best->announcement.gateway)
        return nullptr;
    consumed = size;
    return best;
}

void BitchatBridge::privateDirect(PrivateSession &session, const Peer &peer, Bytes text, uint32_t now)
{
    char reply[160];
    const auto say = [this](const char *line) { replyPrivately(line, std::strlen(line)); };
    if (!dmEnabled) {
        say("Mensagens privadas pelo LoRa estão desligadas neste rádio. / Direct messages over LoRa are off here.");
        return;
    }
    const size_t limit = host->directTextLimit();
    if (!limit) {
        say("Este rádio não manda mensagens diretas pelo LoRa. / This radio sends no direct messages over LoRa.");
        return;
    }
    // Only a phone connected here directly, whose latest direct announce came on this chat's own connection after
    // it opened: the chat proves the ID, not the announce, and the table may hold another device's keys and name
    // for that ID (one that announced it first, or over another link). The message goes out under that name, and
    // the phone's conversation holds those keys against every other announce. "Directly" is the hop count, which
    // is not signed: a device that announced the ID first and passes on the phone's packets as if direct still
    // gets the message out under its own name (the answer below shows the name).
    const uint32_t opened = session.link == NO_LINK ? 0 : bleOpenedAt(session.link);
    if (!opened || peer.link != session.link || !peer.linkAt || uint32_t(now - peer.linkAt) > uint32_t(now - opened)) {
        say("Conecte o Bitchat direto a esta ponte e tente de novo em instantes. / Connect directly to this bridge and "
            "try again shortly.");
        return;
    }
    // Each phone's conversation with a contact is kept for half an hour, and none under way gives way to another:
    // not to another phone writing to the same contact, nor to messages to other contacts, nor to the phone's own to
    // a new one (a conversation gone early would leave a phone with its name the only one that wrote, and the
    // writer's ID free to take). A phone holds at most half of them. With all of them held a new one waits, told so
    // before the limit below is spent when the phone holds none.
    const auto live = [now](const Runtime::DirectThread &thread) {
        return thread.used && Throttle::isWithinTimespanMsAt(thread.at, Runtime::DirectThread::HINT_MS, now);
    };
    static const char *const TOO_MANY =
        "Aguarde: conversas pelo LoRa demais em aberto. / Please wait: too many LoRa conversations open.";
    size_t own = 0, held = 0;
    for (const auto &thread : runtime->threads)
        if (live(thread)) {
            ++held;
            own += thread.phone == session.peer;
        }
    if (!own && held >= runtime->threads.size()) {
        say(TOO_MANY);
        return;
    }
    // Every lookup counts as a message, found or not: a phone cannot probe the owner's list name by name.
    if (!session.directs.admit(now, 2, 20000) || !runtime->directs.admit(now, 5, 180000)) {
        say("Aguarde um pouco: limite de mensagens pelo LoRa. / Please wait: LoRa message limit.");
        return;
    }
    const Bytes rest{text.data + 1, text.size - 1};
    MeshHost::LoraContact contact{};
    size_t consumed = 0;
    bool ambiguous = false;
    const bool found = host->findContact(reinterpret_cast<const char *>(rest.data), rest.size, contact, consumed, ambiguous);
    contact.name[sizeof(contact.name) - 1] = 0;
    if (!found && rest.size + 2 < 64) {
        // The name alone, with nothing after it.
        char probe[64];
        std::memcpy(probe, rest.data, rest.size);
        std::memcpy(probe + rest.size, " .", 2);
        size_t whole = 0;
        bool twice = false;
        if (host->findContact(probe, rest.size + 2, contact, whole, twice) && whole == rest.size) {
            contact.name[sizeof(contact.name) - 1] = 0;
            snprintf(reply, sizeof(reply), "Escreva a mensagem depois do nome: @%s texto.", contact.name);
            say(reply);
            return;
        }
    }
    if (!found) {
        // The same answer for a name that is not there and one that is not a favourite.
        char word[33];
        firstWord(rest, word, sizeof(word));
        snprintf(reply, sizeof(reply),
                 "Não é possível mandar a \"%s\": só aos favoritos do rádio. / Only the radio's favourites.", word);
        say(reply);
        return;
    }
    if (ambiguous) {
        snprintf(reply, sizeof(reply), "Há mais de um contato \"%s\"; mensagem não enviada.", contact.name);
        say(reply);
        return;
    }
    const Bytes body = trimmedStart({rest.data + consumed, rest.size - consumed});
    if (!body.size) {
        snprintf(reply, sizeof(reply), "Escreva a mensagem depois do nome: @%s texto.", contact.name);
        say(reply);
        return;
    }
    char label[LABEL_LIMIT + 8];
    peerLabel(peer, label, sizeof(label));
    char line[256];
    const int size = snprintf(line, sizeof(line), TO_LORA, label, int(body.size), reinterpret_cast<const char *>(body.data));
    if (size < 0 || size_t(size) >= sizeof(line) || size_t(size) > limit) {
        const int room = int(limit) - int(std::strlen(label)) - int(TO_LORA_OVERHEAD);
        snprintf(reply, sizeof(reply), "Mensagem longa demais: até %d bytes.", room > 0 ? room : 0);
        say(reply);
        return;
    }
    // The first message of a conversation tells the contact how to answer this phone, when it fits.
    Runtime::DirectThread *slot = nullptr;
    bool hinted = false;
    for (auto &thread : runtime->threads)
        if (live(thread) && thread.phone == session.peer &&
            std::equal(thread.contact.begin(), thread.contact.end(), contact.id)) {
            slot = &thread;
            hinted = thread.hinted;
        }
    if (!slot && own < runtime->threads.size() / 2)
        for (auto &thread : runtime->threads)
            if (!live(thread)) {
                slot = &thread;
                break;
            }
    if (!slot) {
        say(TOO_MANY);
        return;
    }
    size_t length = size_t(size);
    if (!hinted) {
        const int more = snprintf(line + length, sizeof(line) - length, ANSWER_HINT, label);
        if (more > 0 && length + size_t(more) < sizeof(line) && length + size_t(more) <= limit)
            length += size_t(more);
        else
            line[length] = 0;
    }
    flatten(line, length);
    // Dated by the bridge's clock, unique to the second as MeshCore wants it.
    const uint32_t seconds = std::max<uint32_t>(uint32_t(utc() / 1000), runtime->directSeconds + 1);
    if (!host->sendDirectText(contact.id, seconds, line, length)) {
        say("Não foi possível enviar agora; tente de novo. / Could not send now; try again.");
        return;
    }
    runtime->directSeconds = seconds;
    slot->phone = session.peer;
    std::copy_n(contact.id, slot->contact.size(), slot->contact.begin());
    slot->at = now;
    slot->used = true;
    slot->hinted = true;
    keepWriters(now);
    // The name it went out under, as the contact sees it: the phone can tell when it is not its own (see the
    // check above: a device in the phone's path can pass for it, the hops not being signed).
    snprintf(reply, sizeof(reply), "Enviado a %s pelo LoRa como [Bitchat %s].", contact.name, label);
    say(reply);
}

void BitchatBridge::keepWriters(uint32_t now)
{
    if (!runtime)
        return;
    for (auto &thread : runtime->threads)
        if (thread.used && !Throttle::isWithinTimespanMsAt(thread.at, Runtime::DirectThread::HINT_MS, now))
            thread = {};
    if (!runtime->peers)
        return;
    for (size_t i = 0; i < PeerTable::CAPACITY; ++i) {
        Peer &entry = runtime->peers->slot(i);
        entry.wrote = false;
        if (entry.used)
            for (const auto &thread : runtime->threads)
                if (thread.used && thread.phone == entry.id)
                    entry.wrote = true;
    }
}

void BitchatBridge::directText(const uint8_t id[8], const char *name, const char *text, size_t size)
{
    // Only the owner's favourites reach Bitchat.
    if (!runtime || !dmEnabled || !identityReady || !text || !size || !host->favouriteContact(id))
        return;
    const uint32_t now = millis();
    size = strnlen(text, size);
    Bytes body{reinterpret_cast<const uint8_t *>(text), size};
    // A resend of the same message (its ack was lost) is passed on once.
    const uint32_t hash = textHash(body);
    for (const auto &recent : runtime->recentDirects)
        if (recent.at && recent.hash == hash && std::equal(recent.from.begin(), recent.from.end(), id) &&
            Throttle::isWithinTimespanMsAt(recent.at, Runtime::RecentDirect::KEEP_MS, now))
            return;
    PeerId phone{};
    bool target = false;
    // "@ana ..." names a phone here.
    if (body.size > 1 && body.data[0] == '@') {
        size_t consumed = 0;
        if (Peer *peer = namedPhone({body.data + 1, body.size - 1}, id, consumed)) {
            phone = peer->id;
            target = true;
            body = trimmedStart({body.data + 1 + consumed, body.size - 1 - consumed});
        }
    }
    if (!target || !body.size || !validUtf8(body))
        return;
    auto &recent = runtime->recentDirects[runtime->nextRecentDirect];
    runtime->nextRecentDirect = uint8_t((runtime->nextRecentDirect + 1) % runtime->recentDirects.size());
    std::copy_n(id, recent.from.size(), recent.from.begin());
    recent.hash = hash;
    recent.at = now ? now : 1;
    char line[256];
    char sender[33];
    snprintf(sender, sizeof(sender), "%s", name && name[0] ? name : "?");
    const int length = snprintf(line, sizeof(line), FROM_LORA, sender, int(body.size), reinterpret_cast<const char *>(body.data));
    if (length < 0)
        return;
    // Cut on a character boundary, the cut position itself being the first byte left out.
    size_t cut = std::min<size_t>(size_t(length), sizeof(line) - 1);
    while (cut && cut < size_t(length) && (uint8_t(line[cut]) & 0xc0) == 0x80)
        --cut;
    flatten(line, cut);
    // Kept until the phone says it got it, the oldest of that phone or that sender giving way when full.
    if (!allocateBuffer(runtime->mailbox))
        return;
    size_t forPhone = 0, fromSender = 0;
    Mailbox::Item *oldestPhone = nullptr, *oldestSender = nullptr, *oldest = nullptr, *free = nullptr;
    for (auto &item : runtime->mailbox->items) {
        if (item.used && !Throttle::isWithinTimespanMsAt(item.at, MAIL_MS, now)) {
            noiseWipe(&item, sizeof(item));
            item = {};
        }
        if (!item.used) {
            if (!free)
                free = &item;
            continue;
        }
        if (item.phone == phone) {
            ++forPhone;
            if (!oldestPhone || int32_t(item.at - oldestPhone->at) < 0)
                oldestPhone = &item;
        }
        if (std::equal(item.from.begin(), item.from.end(), id)) {
            ++fromSender;
            if (!oldestSender || int32_t(item.at - oldestSender->at) < 0)
                oldestSender = &item;
        }
        if (!oldest || int32_t(item.at - oldest->at) < 0)
            oldest = &item;
    }
    Mailbox::Item *slot = forPhone >= MAIL_PER_PHONE      ? oldestPhone
                          : fromSender >= MAIL_PER_SENDER ? oldestSender
                          : free                          ? free
                                                          : oldest;
    noiseWipe(slot, sizeof(*slot));
    *slot = {};
    slot->phone = phone;
    std::copy_n(id, slot->from.size(), slot->from.begin());
    slot->at = now;
    slot->size = uint8_t(cut);
    std::memcpy(slot->text, line, cut);
    slot->used = true;
    // Straight away when the phone's chat is open and the phone is on its link now; else when it comes back.
    if (PrivateSession *session = privateSession(phone, now, false))
        if (session->ready) {
            deliverMail(*session, now);
            return;
        }
    offerMail(phone, now);
}

void BitchatBridge::deliverMail(PrivateSession &session, uint32_t now)
{
    if (!runtime || !runtime->mailbox || !session.ready)
        return;
    if (!dmEnabled) {
        noiseWipe(runtime->mailbox.get(), sizeof(Mailbox));
        runtime->mailbox.reset();
        return;
    }
    // Oldest first; each one sent only to the phone's own link, and again later if it is not acknowledged.
    for (;;) {
        Mailbox::Item *next = nullptr;
        for (auto &item : runtime->mailbox->items) {
            if (item.used && !Throttle::isWithinTimespanMsAt(item.at, MAIL_MS, now)) {
                noiseWipe(&item, sizeof(item));
                item = {};
            }
            if (item.used && item.phone == session.peer &&
                (!item.sentAt || !Throttle::isWithinTimespanMsAt(item.sentAt, RESEND_MS, now)) &&
                (!next || int32_t(item.at - next->at) < 0))
                next = &item;
        }
        if (!next || !sendPrivateText(session, next->text, next->size, next->id, true))
            return;
        next->sentAt = now ? now : 1;
    }
}

void BitchatBridge::mailAcknowledged(const PeerId &phone, Bytes id)
{
    if (!runtime || !runtime->mailbox || id.size != 36)
        return;
    for (auto &item : runtime->mailbox->items)
        if (item.used && item.sentAt && item.phone == phone && std::memcmp(item.id, id.data, 36) == 0) {
            noiseWipe(&item, sizeof(item));
            item = {};
        }
}

void BitchatBridge::offerMail(const PeerId &phone, uint32_t now)
{
    if (!runtime || !runtime->mailbox || !dmEnabled)
        return;
    const bool waiting = std::any_of(runtime->mailbox->items.begin(), runtime->mailbox->items.end(),
                                     [&](const Mailbox::Item &item) { return item.used && item.phone == phone; });
    if (!waiting)
        return;
    // Only a phone here, that announced itself to this radio a moment ago.
    const Peer *peer = runtime->peers->find(phone);
    if (!peer || peer->remote || peer->announcement.gateway || !peer->localAt ||
        !Throttle::isWithinTimespanMsAt(peer->localAt, HERE_MS, now))
        return;
    PrivateSession *session = privateSession(phone, now, true);
    if (!session)
        return;
    if (session->ready)
        deliverMail(*session, now);
    else
        initiatePrivate(*session, now);
}
#endif
