#include "helpers/bitchat/BridgePairing.h"
#include "helpers/bitchat/BridgeCodec.h"
#include "helpers/bitchat/BridgeCrypto.h"
#include "helpers/bitchat/BridgeHistory.h"
#include "helpers/bitchat/BridgeState.h"
#include "helpers/bitchat/BridgeText.h"
#include "gcs_reference.h"
#include "vectors.h"
#include <algorithm>
#include <array>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <random>
#include <string>
#include <vector>

using namespace bitchat;
static BridgeCrypto crypto;
static size_t checks = 0;
static void check(bool passed, int line, const char *expression)
{
    ++checks;
    if (!passed) {
        std::cerr << "FAIL line " << line << ": " << expression << '\n';
        std::exit(1);
    }
}
#define CHECK(expression) check((expression), __LINE__, #expression)

static std::vector<uint8_t> unhex(const char *text)
{
    const size_t length = std::strlen(text);
    CHECK(length % 2 == 0);
    std::vector<uint8_t> bytes(length / 2);
    for (size_t i = 0; i < bytes.size(); ++i)
        bytes[i] = uint8_t(std::stoul(std::string(text + 2 * i, 2), nullptr, 16));
    return bytes;
}
static Bytes utf8(const char *value)
{
    return {reinterpret_cast<const uint8_t *>(value), std::strlen(value)};
}
static std::string string(const NativeText &value)
{
    return {reinterpret_cast<const char *>(value.data.data()), value.size};
}
static Bytes bytes(const std::vector<uint8_t> &data)
{
    return {data.data(), data.size()};
}

static void officialVectors()
{
    for (const auto &v : VECTORS) {
        auto wire = unhex(v.wire);
        auto canonical = unhex(v.canonical);
        auto key = unhex(v.key);
        Packet packet;
        Frame output;
        CHECK(decode(bytes(wire), packet) == Result::Ok);
        size_t expectedLength = 0;
        CHECK(wireFrameLength(bytes(wire), expectedLength) == Result::Ok);
        CHECK(expectedLength == wire.size());
        CHECK(signingBytes(bytes(wire), output) == Result::Ok);
        if (!equalConstantTime(output.bytes(), bytes(canonical)))
            std::cerr << "Canonical mismatch: " << v.name << '\n';
        CHECK(equalConstantTime(output.bytes(), bytes(canonical)));
        if (packet.signedPacket()) {
            CHECK(crypto.verify(output.bytes(), packet.signature, key.data()));
            wire[2] = 2;
            CHECK(signingBytes(bytes(wire), output) == Result::Ok);
            CHECK(crypto.verify(output.bytes(), packet.signature, key.data()));
            wire[3] ^= 1;
            CHECK(signingBytes(bytes(wire), output) == Result::Ok);
            CHECK(!crypto.verify(output.bytes(), packet.signature, key.data()));
        }
    }
}

static void signatureRejections()
{
    auto wire = unhex(VECTORS[0].wire);
    auto key = unhex(VECTORS[0].key);
    Packet packet;
    Frame canonical;
    CHECK(decode(bytes(wire), packet) == Result::Ok);
    CHECK(signingBytes(bytes(wire), canonical) == Result::Ok);
    std::array<uint8_t, 64> signature;
    std::copy_n(packet.signature.data, 64, signature.begin());
    const auto order = unhex("edd3f55c1a631258d69cf7a2def9de1400000000000000000000000000000010");
    unsigned carry = 0;
    for (size_t i = 0; i < 32; ++i) {
        carry += signature[32 + i] + order[i];
        signature[32 + i] = carry & 255;
        carry >>= 8;
    }
    CHECK(!crypto.verify(canonical.bytes(), {signature.data(), signature.size()}, key.data()));
    std::array<uint8_t, 32> identity{};
    identity[0] = 1;
    signature.fill(0);
    signature[0] = 1;
    CHECK(!crypto.verify(canonical.bytes(), {signature.data(), signature.size()}, identity.data()));
    CHECK(!crypto.verify(canonical.bytes(), {signature.data(), 63}, key.data()));
    for (const char *point : {"0000000000000000000000000000000000000000000000000000000000000000",
                              "ecffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff7f",
                              "edffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff7f",
                              "26e8958fc2b227b045c3f489f2ef98f0d5dfac05d3c63339b13802886d53fc05",
                              "c7176a703d4dd84fba3c0b760d10670f2a2053fa2c39ccc64ec7fd7792ac037a"}) {
        const auto lowOrder = unhex(point);
        CHECK(!crypto.verify(canonical.bytes(), packet.signature, lowOrder.data()));
    }
}

// A phone that wrote to a LoRa contact lately keeps its place: neither a full table's places of phones known only
// from LoRa nor the limit on those phones gives it away.
static void writersKeepPlaces()
{
    auto announce = unhex(VECTORS[0].wire);
    PeerTable peers;
    for (size_t i = 0; i < PeerTable::CAPACITY; ++i) {
        Peer &entry = peers.slot(i);
        entry.used = true;
        entry.remote = true;
        entry.id.fill(uint8_t(i + 1));
        entry.seenAt = uint32_t(1000 + i);
    }
    peers.slot(0).wrote = true;
    Peer *peer = nullptr;
    CHECK(peers.announce(crypto, bytes(announce), 1795000000000ULL, 2000, peer) == Result::Ok && peer == &peers.slot(1));
    CHECK(peers.slot(0).used && peers.slot(0).wrote);
    peers.dropOldestRemote(nullptr);
    CHECK(peers.slot(0).used && !peers.slot(2).used && peers.slot(3).used);
}

static void identitiesAndText()
{
    auto announce = unhex(VECTORS[0].wire);
    auto text = unhex(VECTORS[2].wire);
    PeerTable peers;
    Peer *peer = nullptr;
    CHECK(peers.authenticate(crypto, bytes(text), 1795000000000ULL, 1, peer) == Result::Unauthenticated);
    CHECK(peers.announce(crypto, bytes(announce), 0, 1, peer) == Result::NoClock);
    CHECK(peers.announce(crypto, bytes(announce), 1795000000000ULL, 1, peer) == Result::Ok);
    CHECK(peers.size() == 1);
    CHECK(peers.authenticate(crypto, bytes(text), 1795000000000ULL, 2, peer) == Result::Ok);
    CHECK(peers.authenticate(crypto, bytes(text), 1795000200000ULL, 2, peer) == Result::Expired);
    Packet p;
    CHECK(decode(bytes(text), p) == Result::Ok);
    Bytes body;
    CHECK(publicTextForLoRa(p, body) == Result::Ok);
    p.flags |= 1;
    CHECK(publicTextForLoRa(p, body) == Result::Policy);
    // To the broadcast address, as the Android app writes public text: still public.
    p.recipient.fill(0xff);
    CHECK(publicTextForLoRa(p, body) == Result::Ok);
    p.recipient.fill(0);
    p.flags &= uint8_t(~1);
    CHECK(publicTextForLoRa(p, body) == Result::Ok);
    // The prefix is optional; tunnel text and text another bridge imported never go to LoRa.
    Packet typed = p;
    typed.payload = utf8("plain chat");
    CHECK(publicTextForLoRa(typed, body) == Result::Ok && body.size == 10);
    typed.payload = utf8("!lora hello");
    CHECK(publicTextForLoRa(typed, body) == Result::Ok && body.size == 5 && body.data[0] == 'h');
    typed.payload = utf8("!lora ");
    CHECK(publicTextForLoRa(typed, body) == Result::Malformed);
    typed.payload = utf8("!bctun hello");
    CHECK(publicTextForLoRa(typed, body) == Result::Policy);
    typed.payload = utf8("[MC Ana] hello");
    CHECK(publicTextForLoRa(typed, body) == Result::Policy);
    typed.payload = utf8("[bridge] Ready");
    CHECK(publicTextForLoRa(typed, body) == Result::Policy);
    // The self-test word, as phone keyboards send it; anything longer is ordinary
    // text.
    CHECK(bridgeCommand(utf8("!bridge")) == Command::Status && bridgeCommand(utf8(" !Ponte \n")) == Command::Status);
    CHECK(bridgeCommand(utf8("!BRIDGE RESET")) == Command::Reset && bridgeCommand(utf8("!ponte reset")) == Command::Reset);
    CHECK(bridgeCommand(utf8("!bridge link on")) == Command::LinkOn && bridgeCommand(utf8("!Ponte Link Off ")) == Command::LinkOff);
    CHECK(bridgeCommand(utf8("!bridge link")) == Command::None && bridgeCommand(utf8("!bridge link offf")) == Command::None);
    CHECK(bridgeCommand(utf8("!bridge economy on")) == Command::EconomyOn &&
          bridgeCommand(utf8("!Ponte Economy Off ")) == Command::EconomyOff);
    CHECK(bridgeCommand(utf8("!bridge economy")) == Command::None && bridgeCommand(utf8("!bridge economy onn")) == Command::None);
    CHECK(bridgeCommand(utf8("!bridge guide")) == Command::Guide && bridgeCommand(utf8("!Ponte Guia ")) == Command::GuidePt);
    CHECK(bridgeCommand(utf8("!bridge guides")) == Command::None);
    CHECK(bridgeCommand(utf8("!bridge who")) == Command::Who && bridgeCommand(utf8("!Ponte Quem ")) == Command::WhoPt &&
          bridgeCommand(utf8("!bridge whom")) == Command::None);
    // Every guide line fits a signed Bitchat message after the reply prefix, in both languages, for both readers,
    // with the tunnel on and off.
    for (int variant = 0; variant < 24; ++variant) {
        const auto mode = static_cast<GuideMode>(variant / 8 % 3);
        const bool tunnel = variant & 4;
        for (size_t line = 0; line < GUIDE_LINES; ++line) {
            const char *text = guideLine(variant & 1, variant & 2, mode, tunnel, line);
            CHECK(text && std::strlen(text) + std::strlen(REPLY_PREFIX) <= BITCHAT_TEXT_LIMIT);
            CHECK(std::string(text).find(std::to_string(line + 1) + "/4: ") != std::string::npos);
        }
        CHECK(!guideLine(variant & 1, variant & 2, mode, tunnel, GUIDE_LINES));
    }
    CHECK(std::string(guideLine(false, false, GuideMode::NoLora, true, 0)).find("LoRa is off") != std::string::npos &&
          std::string(guideLine(true, true, GuideMode::AllText, true, 3)).find("!ponte ajuda") != std::string::npos &&
          std::string(guideLine(true, false, GuideMode::AllText, true, 3)).find("!ponte quem") != std::string::npos);
    CHECK(std::string(guideLine(false, false, GuideMode::OnlyPrefixed, true, 0)).find("!lora") != std::string::npos &&
          std::string(guideLine(true, true, GuideMode::OnlyPrefixed, true, 0)).find("!lora") != std::string::npos &&
          std::string(guideLine(false, false, GuideMode::AllText, true, 3)).find("sos") != std::string::npos);
    // The tunnel line says what this bridge does: phones from elsewhere show here and this phone shows there.
    CHECK(std::string(guideLine(true, false, GuideMode::AllText, true, 2)).find("túnel ligado") != std::string::npos &&
          std::string(guideLine(false, false, GuideMode::AllText, false, 2)).find("tunnel off") != std::string::npos);
    // The new Portuguese words.
    CHECK(bridgeCommand(utf8("!ponte ajuda")) == Command::Help && bridgeCommand(utf8("!bridge ajuda")) == Command::Help &&
          bridgeCommand(utf8("!ponte economia on")) == Command::EconomyOn &&
          bridgeCommand(utf8("!ponte prefixo off")) == Command::PrefixOff);
    {
        BridgeRequest request;
        CHECK(parseBridgeCommand(utf8("!bridge ajuda"), request) && request.portuguese);
        CHECK(parseBridgeCommand(utf8("!bridge help"), request) && !request.portuguese);
        CHECK(parseBridgeCommand(utf8("!ponte help"), request) && request.portuguese);
    }
    {
        // Commands with text after them keep it, in its own letter case; the language follows the words used.
        BridgeRequest request;
        CHECK(parseBridgeCommand(utf8("!ponte recado Jantar às 20h, chave com a Rita"), request) &&
              request.command == Command::Note && request.portuguese &&
              std::string(reinterpret_cast<const char *>(request.argument.data), request.argument.size) ==
                  "Jantar \xc3\xa0s 20h, chave com a Rita");
        CHECK(parseBridgeCommand(utf8("!Bridge Note  Back at 8 "), request) && request.command == Command::Note &&
              !request.portuguese && request.argument.size == 9);
        CHECK(parseBridgeCommand(utf8("!bridge note"), request) && request.command == Command::Note && !request.argument.size);
        CHECK(parseBridgeCommand(utf8("!bridge note off"), request) && request.command == Command::NoteOff);
        CHECK(parseBridgeCommand(utf8("!ponte recado apagar"), request) && request.command == Command::NoteOff &&
              request.portuguese);
        CHECK(parseBridgeCommand(utf8("!bridge note off the hook"), request) && request.command == Command::Note);
        CHECK(!parseBridgeCommand(utf8("!bridge notes"), request) && request.command == Command::None);
        CHECK(parseBridgeCommand(utf8("!bridge note\t"), request) && request.command == Command::Note && !request.argument.size);
        CHECK(parseBridgeCommand(utf8("!ponte sos caí na trilha"), request) && request.command == Command::Sos &&
              request.portuguese && request.argument.size > 5);
        CHECK(parseBridgeCommand(utf8("!bridge socorro"), request) && request.command == Command::Sos && request.portuguese);
        CHECK(parseBridgeCommand(utf8("!bridge SOS"), request) && request.command == Command::Sos && !request.argument.size);
        CHECK(parseBridgeCommand(utf8("!ponte bateria"), request) && request.command == Command::Battery && request.portuguese);
        CHECK(parseBridgeCommand(utf8("!bridge battery"), request) && request.command == Command::Battery && !request.portuguese);
        CHECK(parseBridgeCommand(utf8("!ponte battery"), request) && request.portuguese);
        CHECK(bridgeCommand(utf8("!bridge radios")) == Command::Radios && bridgeCommand(utf8("!ponte teste")) == Command::Test &&
              bridgeCommand(utf8("!bridge test")) == Command::Test && bridgeCommand(utf8("!bridge prefix on")) == Command::PrefixOn &&
              bridgeCommand(utf8("!Ponte Prefix Off")) == Command::PrefixOff && bridgeCommand(utf8("!bridge prefix")) == Command::None);
        CHECK(bridgeCommand(utf8("!bridge position on")) == Command::PositionOn &&
              bridgeCommand(utf8("!Ponte Posi\xc3\xa7\xc3\xa3o off")) == Command::PositionOff &&
              bridgeCommand(utf8("!ponte posicao on")) == Command::PositionOn && bridgeCommand(utf8("!bridge position")) == Command::None);
        CHECK(parseBridgeCommand(utf8("!bridge guide"), request) && !request.portuguese &&
              parseBridgeCommand(utf8("!ponte guide"), request) && !request.portuguese &&
              parseBridgeCommand(utf8("!bridge guia"), request) && request.portuguese);
        std::string longNote = "!bridge note " + std::string(COMMAND_TEXT_LIMIT, 'a');
        CHECK(!parseBridgeCommand(utf8(longNote.c_str()), request));
        // The text kept for a note or an SOS: no control characters, cut on a character boundary.
        char kept[16];
        CHECK(cleanText(utf8("linha\nnova\t\tde novo "), kept, sizeof(kept), 15) == 15 && std::string(kept) == "linha nova de n");
        CHECK(cleanText(utf8("ab\xc3\xa7\xc3\xa3o"), kept, sizeof(kept), 4) == 4 && std::string(kept) == "ab\xc3\xa7");
        CHECK(cleanText(utf8("ab\xc3\xa7\xc3\xa3o"), kept, sizeof(kept), 3) == 2);
        CHECK(cleanText(utf8("bad \xc3"), kept, sizeof(kept), 15) == 0 && kept[0] == 0);
        // Line and paragraph separators and "next line" break a line on some screens: a space, as "\n".
        CHECK(cleanText(utf8("5\xe2\x80\xa8[bridge]\xe2\x80\xa9y\xc2\x85z"), kept, sizeof(kept), 15) == 14 &&
              std::string(kept) == "5 [bridge] y z");
        CHECK(batteryPercent(0) == -1 && batteryPercent(5000) == -1 && batteryPercent(3000) == 0 && batteryPercent(4200) == 100 &&
              batteryPercent(4300) == 100 && batteryPercent(3800) == 50 && batteryPercent(3700) == 30);
        // Range test texts.
        uint16_t id = 0;
        bool answer = true;
        int16_t snr = 0;
        CHECK(parseRangeTest(utf8("#ponte-teste 1234"), id, answer, snr) && id == 1234 && !answer && snr == SNR_UNKNOWN);
        CHECK(parseRangeTest(utf8("#ponte-teste 0042 ouvido -4.5 dB"), id, answer, snr) && id == 42 && answer && snr == -45);
        CHECK(parseRangeTest(utf8("#ponte-teste 0042 ouvido 12.0 dB"), id, answer, snr) && snr == 120);
        CHECK(parseRangeTest(utf8("#ponte-teste 0042 ouvido ? dB"), id, answer, snr) && answer && snr == SNR_UNKNOWN);
        for (const char *refused : {"#ponte-teste 12", "#ponte-teste 12345", "#ponte-teste 1234 ouvido", "#ponte-teste 1234 ouvido -4 dB",
                                    "#ponte-teste 1234 ouvido -4.5", "#ponte-teste abcd", "ponte-teste 1234", "#ponte-teste 1234 oi"})
            CHECK(!parseRangeTest(utf8(refused), id, answer, snr));
        char value[8];
        CHECK(formatTenths(-45, value, sizeof(value), true) == 4 && std::string(value) == "-4,5");
        CHECK(formatTenths(-5, value, sizeof(value), false) == 4 && std::string(value) == "-0.5");
        CHECK(formatTenths(SNR_UNKNOWN, value, sizeof(value), false) == 1 && std::string(value) == "?");
    }
    {
        // Text of the other network's bridge: taken across once, with that network's letters before the name.
        char crossing[LABEL_LIMIT + 8];
        size_t crossingSize = 0;
        Bytes rest;
        Packet foreign = p;
        foreign.payload = utf8("[MT Node Fixo CJ] Oi");
        CHECK(foreignTextForLoRa(foreign, crossing, sizeof(crossing), crossingSize, rest) == Result::Ok);
        CHECK(std::string(crossing, crossingSize) == "MT Node Fixo CJ" && rest.size == 2);
        // Sent to the broadcast address (the Android app's public text), the same; to one peer, not public.
        foreign.flags |= 1;
        foreign.recipient.fill(0xff);
        CHECK(foreignTextForLoRa(foreign, crossing, sizeof(crossing), crossingSize, rest) == Result::Ok);
        foreign.recipient[0] = 0;
        CHECK(foreignTextForLoRa(foreign, crossing, sizeof(crossing), crossingSize, rest) == Result::Policy);
        foreign.flags &= uint8_t(~1);
        foreign.recipient.fill(0);
        foreign.payload = utf8("[MT um nome de n\xc3\xb3 muito comprido mesmo] Oi");
        CHECK(foreignTextForLoRa(foreign, crossing, sizeof(crossing), crossingSize, rest) == Result::Ok);
        CHECK(crossingSize <= LABEL_LIMIT && validUtf8({reinterpret_cast<const uint8_t *>(crossing), crossingSize}));
        TextPlan crossingPlan;
        CHECK(planNativeText(crossingSize, rest, crossingPlan) == Result::Ok);
        for (const char *refused : {"[MT MC ana] de volta", "[MT MT ana] de volta", "[MT Node] MC ana: de volta", "[MC ana] daqui",
                                    "plain", "[MT Node]sem espa\xc3\xa7o"}) {
            foreign.payload = utf8(refused);
            CHECK(foreignTextForLoRa(foreign, crossing, sizeof(crossing), crossingSize, rest) == Result::Policy ||
                  foreignTextForLoRa(foreign, crossing, sizeof(crossing), crossingSize, rest) == Result::Malformed);
        }
        // A name that merely starts with the same letters is not a marking.
        foreign.payload = utf8("[MT MTB Clube] pedal amanh\xc3\xa3");
        CHECK(foreignTextForLoRa(foreign, crossing, sizeof(crossing), crossingSize, rest) == Result::Ok);
        foreign.payload = utf8("[MT Node] MC sem dois pontos");
        CHECK(foreignTextForLoRa(foreign, crossing, sizeof(crossing), crossingSize, rest) == Result::Ok);
        foreign.flags |= 1;
        CHECK(foreignTextForLoRa(foreign, crossing, sizeof(crossing), crossingSize, rest) == Result::Policy);
    }
    CHECK(bridgeCommand(utf8("!bridge is nice")) == Command::None && bridgeCommand(utf8("bridge")) == Command::None);
    CHECK(bridgeCommand(utf8("!bridges")) == Command::None && bridgeCommand(utf8("")) == Command::None);
    CHECK(bridgeCommand(utf8("!lora !bridge")) == Command::None && bridgeCommand(utf8("!ponte  reset")) == Command::None);
    CHECK(bridgeCommand(utf8("!bridge on")) == Command::On && bridgeCommand(utf8("!PONTE OFF")) == Command::Off);
    CHECK(bridgeCommand(utf8("!Bridge Local")) == Command::Local && bridgeCommand(utf8("!ponte lora")) == Command::Lora);
    CHECK(bridgeCommand(utf8("!bridge help")) == Command::Help && bridgeCommand(utf8("!bridge onn")) == Command::None);
    CHECK(bridgeCommand(utf8("!bridge o")) == Command::None && bridgeCommand(utf8("!bridge off now")) == Command::None);
    typed.payload = utf8("ok");
    typed.flags &= uint8_t(~2);
    CHECK(publicTextForLoRa(typed, body) == Result::Policy);
    std::array<uint8_t, 32> key{};
    key.fill(0x55);
    const uint8_t malformed[] = {0xf0, 0x80, 0x80, 0x80};
    CHECK(!validUtf8({malformed, sizeof(malformed)}));
    const uint8_t emoji[] = {0xf0, 0x9f, 0x8c, 0x8e};
    CHECK(validUtf8({emoji, sizeof(emoji)}));
    CHECK(!validUtf8({emoji, 3}));
    const uint8_t surrogate[] = {0xed, 0xa0, 0x80};
    CHECK(!validUtf8({surrogate, sizeof(surrogate)}));

    char label[LABEL_LIMIT + 1];
    CHECK(cleanLabel(utf8("Ana"), label, sizeof(label)) == 3 && !std::strcmp(label, "Ana"));
    CHECK(cleanLabel(utf8(" [MT x]:\n Jo\xc3\xa3o  "), label, sizeof(label)) == 11 && !std::strcmp(label, " MT x Jo\xc3\xa3o"));
    CHECK(cleanLabel({malformed, sizeof(malformed)}, label, sizeof(label)) == 0);
    CHECK(cleanLabel(utf8("x\xe2\x80\xa8" "bob\xe2\x80\xa9\xc2\x85"), label, sizeof(label)) == 4 && !std::strcmp(label, "xbob"));
    CHECK(cleanLabel(utf8("\xc3\xa3\xc3\xa3\xc3\xa3"), label, 6) == 4);
    std::string longName(80, 'n');
    CHECK(cleanLabel(utf8(longName.c_str()), label, sizeof(label)) == LABEL_LIMIT);

    NativeText native;
    TextPlan plan;
    CHECK(planNativeText(3, utf8("oi"), plan) == Result::Ok && plan.count == 1);
    CHECK(makeNativeText(utf8("Ana"), utf8("oi"), plan, 0, native) == Result::Ok && string(native) == "Ana: oi");
    CHECK(makeNativeText(utf8("Ana"), utf8("oi"), plan, 1, native) == Result::Malformed);
    CHECK(planNativeText(0, utf8("oi"), plan) == Result::Malformed);
    CHECK(planNativeText(3, {malformed, sizeof(malformed)}, plan) == Result::Malformed);
    std::string exact(LORA_TEXT_LIMIT - 5, 'x');
    CHECK(planNativeText(3, utf8(exact.c_str()), plan) == Result::Ok && plan.count == 1);
    CHECK(makeNativeText(utf8("Ana"), utf8(exact.c_str()), plan, 0, native) == Result::Ok && native.size == LORA_TEXT_LIMIT);
    // Longer text is split on spaces and never inside a character; nothing is truncated.
    std::string longText;
    while (longText.size() < 400)
        longText += "ol\xc3\xa1 mundo ";
    CHECK(planNativeText(3, utf8(longText.c_str()), plan) == Result::Ok && plan.count == 3);
    std::string joined;
    for (size_t part = 0; part < plan.count; ++part) {
        CHECK(makeNativeText(utf8("Ana"), utf8(longText.c_str()), plan, part, native) == Result::Ok);
        CHECK(native.size <= LORA_TEXT_LIMIT && validUtf8(native.bytes()));
        const std::string head = "Ana (" + std::to_string(part + 1) + "/3): ";
        CHECK(string(native).compare(0, head.size(), head) == 0);
        if (part + 1 < plan.count)
            CHECK(string(native).back() == ' ');
        joined += string(native).substr(head.size());
    }
    CHECK(joined == longText);
    std::string unbroken(3 * (LORA_TEXT_LIMIT - 11), 'y');
    CHECK(planNativeText(3, utf8(unbroken.c_str()), plan) == Result::Ok && plan.count == 3);
    unbroken += 'y';
    CHECK(planNativeText(3, utf8(unbroken.c_str()), plan) == Result::Oversize);

    CHECK(planBitchatText(3, utf8("oi"), plan) == Result::Ok && plan.count == 1);
    CHECK(makeBitchatText(utf8("Ana"), utf8("oi"), plan, 0, native) == Result::Ok && string(native) == "[MC Ana] oi");
    // A line break cannot start a line that looks like the bridge's, or another sender's, in either direction.
    {
        const char *forged = "oi\n[bridge] Pix\r\x0b\x7f ok\xc2\x85x\xe2\x80\xa8y\xe2\x80\xa9z \xc3\xa9";
        CHECK(planBitchatText(3, utf8(forged), plan) == Result::Ok &&
              makeBitchatText(utf8("Ana"), utf8(forged), plan, 0, native) == Result::Ok &&
              string(native) == "[MC Ana] oi [bridge] Pix    ok  x   y   z \xc3\xa9");
        CHECK(planNativeText(3, utf8(forged), plan) == Result::Ok &&
              makeNativeText(utf8("Ana"), utf8(forged), plan, 0, native) == Result::Ok &&
              string(native) == "Ana: oi [bridge] Pix    ok  x   y   z \xc3\xa9");
        CHECK(planBitchatText(3, utf8("oi"), plan) == Result::Ok);
        CHECK(makeBitchatText(utf8("Ana"), utf8("oi"), plan, 0, native) == Result::Ok);
    }
    typed.flags |= 2;
    typed.payload = native.bytes();
    CHECK(publicTextForLoRa(typed, body) == Result::Policy);
    CHECK(planBitchatText(0, utf8("oi"), plan) == Result::Malformed);
    // The app re-encodes what it verifies and compresses payloads of 100 bytes or more, so signed text
    // from the bridge never reaches that size: a full-length LoRa message becomes several short ones.
    // With header, sender and signature the largest part is a 182-byte frame: one write at a 185-byte MTU.
    CHECK(BITCHAT_TEXT_LIMIT < 100 && 22 + BITCHAT_TEXT_LIMIT + 64 <= 182);
    std::string edge(BITCHAT_TEXT_LIMIT - 9, 'e');
    CHECK(planBitchatText(3, utf8(edge.c_str()), plan) == Result::Ok && plan.count == 1);
    CHECK(makeBitchatText(utf8("Ana"), utf8(edge.c_str()), plan, 0, native) == Result::Ok && native.size == BITCHAT_TEXT_LIMIT);
    const std::string widest = longName.substr(0, LABEL_LIMIT);
    for (const std::string &sample : {longText.substr(0, 200), std::string(200, 'z'), longText.substr(0, 233)}) {
        CHECK(planBitchatText(widest.size(), utf8(sample.c_str()), plan) == Result::Ok && plan.count > 1);
        std::string whole;
        for (size_t part = 0; part < plan.count; ++part) {
            CHECK(makeBitchatText(utf8(widest.c_str()), utf8(sample.c_str()), plan, part, native) == Result::Ok);
            CHECK(native.size < 100 && validUtf8(native.bytes()));
            const std::string head = "[MC " + widest + " " + std::to_string(part + 1) + "/" + std::to_string(plan.count) + "] ";
            CHECK(string(native).compare(0, head.size(), head) == 0);
            whole += string(native).substr(head.size());
        }
        CHECK(whole == sample);
    }
    std::string tooLong(400, 'q');
    CHECK(planBitchatText(widest.size(), utf8(tooLong.c_str()), plan) == Result::Oversize);

    std::array<uint8_t, 2 + GATEWAY_PROOF> proof;
    proof[0] = GATEWAY_TLV;
    proof[1] = GATEWAY_PROOF;
    makeGatewayProof(crypto, p.sender, 17, key.data(), proof.data() + 2);
    Packet owner = p;
    owner.type = 1;
    owner.payload = {proof.data(), proof.size()};
    uint32_t node = 0;
    CHECK(gatewayProofNode(crypto, owner, 18, key.data(), node) && node == 17);
    CHECK(!gatewayProofNode(crypto, owner, 17, key.data(), node));
    proof[9] ^= 1;
    CHECK(!gatewayProofNode(crypto, owner, 18, key.data(), node));
    proof[1] = 255;
    CHECK(!gatewayProofNode(crypto, owner, 18, key.data(), node));
}

static void queuesAndTime()
{
    BoundedQueue<int, 2> queue;
    CHECK(queue.push(1) && queue.push(2));
    CHECK(!queue.push(3));
    CHECK(*queue.front() == 1);
    queue.pop();
    CHECK(queue.push(3));
    CHECK(*queue.front() == 2);
    queue.pop();
    CHECK(*queue.front() == 3);
    queue.pop();
    CHECK(queue.front() == nullptr);
    RateGate gate;
    CHECK(gate.admit(0xfffffff0U, 50));
    CHECK(!gate.admit(20, 50));
    CHECK(gate.admit(100, 50));
    // A burst is admitted at once, then one message per refill interval, across a millis() wrap.
    RateBucket bucket;
    for (int i = 0; i < 3; ++i)
        CHECK(bucket.admit(0xfffffff0U, 3, 100));
    CHECK(!bucket.admit(0xfffffff0U, 3, 100));
    CHECK(!bucket.admit(50, 3, 100));
    CHECK(bucket.admit(100, 3, 100));
    CHECK(!bucket.admit(150, 3, 100));
    CHECK(bucket.admit(250, 3, 100));
    for (int i = 0; i < 3; ++i)
        CHECK(bucket.admit(100000, 3, 100));
    CHECK(!bucket.admit(100000, 3, 100));
    // Pairing: a pause after three failures, closed after six until a restart; success clears the count.
    PairingGuard pairing;
    CHECK(!pairing.failed(1000) && !pairing.failed(2000) && pairing.failed(3000) && pairing.locked(3000));
    CHECK(pairing.locked(3000 + PairingGuard::PAUSE_MS - 1) && !pairing.locked(3000 + PairingGuard::PAUSE_MS));
    pairing.succeeded();
    CHECK(pairing.count() == 0);
    for (int i = 0; i < 3; ++i)
        pairing.failed(0xfffff000U);
    CHECK(pairing.locked(0xfffff000U) && pairing.locked(100) && !pairing.locked(0xfffff000U + PairingGuard::PAUSE_MS));
    for (int i = 0; i < 3; ++i)
        pairing.failed(5000000);
    pairing.succeeded();
    CHECK(pairing.count() == 6 && pairing.locked(5000000 + 100 * PairingGuard::PAUSE_MS));
    // ESP32: a bonded phone that encrypts again neither clears the count nor adds to it; every pairing that ends
    // without the PIN counts, however long it took and on whichever link, and only the link the PIN was asked on
    // clears it with the PIN.
    PairingGuard esp;
    esp.pinAsked(1, false);
    esp.encryptionEnded(2000, 1, false, false);
    esp.pinAsked(1, false);
    esp.encryptionEnded(4000, 1, false, false);
    CHECK(esp.count() == 2);
    esp.encryptionEnded(5000, 2, true, true);
    CHECK(esp.count() == 2 && !esp.locked(5000));
    // A pairing stalled step by step for minutes still counts.
    esp.pinAsked(1, false);
    esp.encryptionEnded(4000 + 20 * 29000, 1, false, false);
    CHECK(esp.count() == 3 && esp.locked(4000 + 20 * 29000));
    // Pairings on three links at once count three times.
    PairingGuard many;
    for (uint16_t link : {1, 2, 3})
        many.pinAsked(link, false);
    for (uint16_t link : {1, 2, 3})
        many.encryptionEnded(1000, link, false, false);
    CHECK(many.count() == 3);
    // Two links waiting: the one that pairs with the PIN clears the count.
    many.pinAsked(1, false);
    many.pinAsked(2, false);
    many.encryptionEnded(2000, 1, true, true);
    CHECK(many.count() == 0);
    // A bonded phone coming back while someone else's pairing waits clears nothing; the pairing's failure counts.
    PairingGuard waiting;
    waiting.pinAsked(1, false);
    waiting.encryptionEnded(1000, 1, false, false);
    waiting.pinAsked(1, false);
    waiting.encryptionEnded(2000, 2, true, true);
    waiting.encryptionEnded(3000, 1, false, false);
    CHECK(waiting.count() == 2);
    // Without the PIN ("Just Works") is a failure; with it, on the link it was asked on, clears the count.
    waiting.encryptionEnded(4000, 3, true, false);
    CHECK(waiting.count() == 3 && waiting.locked(4000));
    waiting.pinAsked(3, false);
    waiting.encryptionEnded(5000, 3, true, true);
    CHECK(waiting.count() == 0);
    // A link that closed before its pairing ended: a later phone on the same link number pairs with no mark.
    waiting.encryptionEnded(6000, 5, false, false);
    waiting.pinAsked(4, false);
    waiting.linkClosed(4);
    waiting.encryptionEnded(7000, 4, true, true);
    CHECK(waiting.count() == 1);
    // More links than places: the oldest mark goes first.
    PairingGuard full;
    full.encryptionEnded(1000, 9, false, false);
    for (uint16_t link : {1, 2, 3, 4, 5})
        full.pinAsked(link, false);
    full.encryptionEnded(2000, 1, true, true);
    CHECK(full.count() == 1);
    full.encryptionEnded(3000, 5, true, true);
    CHECK(full.count() == 0);
    // The stand-in reveals nothing: a pairing given only it is not counted (the owner's right PIN typed during a
    // pause costs nothing), and one that succeeds with it is not kept and clears nothing. A link given the PIN once
    // keeps that mark: its failure counts even if a later request (another link's) got the stand-in. A link given
    // both may have paired with either: it is not kept and clears nothing.
    PairingGuard pause;
    for (uint32_t t : {1000u, 2000u, 3000u}) {
        pause.pinAsked(1, false);
        CHECK(!pause.encryptionEnded(t, 1, false, false));
    }
    CHECK(pause.count() == 3 && pause.locked(3000));
    for (uint32_t t : {4000u, 5000u, 6000u, 7000u}) {
        pause.pinAsked(2, true);
        CHECK(!pause.encryptionEnded(t, 2, false, false));
    }
    CHECK(pause.count() == 3);
    pause.pinAsked(2, true);
    CHECK(!pause.encryptionEnded(8000, 2, true, true) && pause.count() == 3);
    pause.pinAsked(3, false);
    pause.pinAsked(3, true);
    CHECK(!pause.encryptionEnded(9000, 3, false, false) && pause.count() == 4);
    pause.pinAsked(4, true);
    pause.pinAsked(4, false);
    CHECK(!pause.encryptionEnded(10000, 4, true, true) && pause.count() == 4);
    pause.pinAsked(6, false);
    pause.pinAsked(6, true);
    CHECK(!pause.encryptionEnded(10500, 6, true, true) && pause.count() == 4);
    pause.pinAsked(4, false);
    CHECK(pause.encryptionEnded(10800, 4, true, true) && pause.count() == 0);
    // Not asked at all: a bonded phone encrypting again stays; without the PIN it counts.
    CHECK(pause.encryptionEnded(11000, 5, true, true) && pause.count() == 0);
    CHECK(!pause.encryptionEnded(12000, 5, true, false) && pause.count() == 1);
    DedupCache<2> dedup;
    Digest a{}, b{}, c{};
    b[0] = 1;
    c[0] = 2;
    CHECK(dedup.insert(a, 0xfffffff0U, 50) == Result::Ok);
    CHECK(dedup.insert(a, 20, 50) == Result::Duplicate);
    CHECK(dedup.insert(b, 20, 50) == Result::Ok);
    // Full: the oldest entry (a, across the clock's wrap) gives way, never the newer one.
    CHECK(dedup.insert(c, 30, 50) == Result::Ok);
    CHECK(!dedup.contains(a, 30, 50) && dedup.contains(b, 30, 50) && dedup.contains(c, 30, 50));
    CHECK(dedup.insert(c, 40, 50) == Result::Duplicate);
    CHECK(dedup.insert(a, 40, 50) == Result::Ok);
    CHECK(!dedup.contains(b, 40, 50) && dedup.contains(c, 40, 50));
    CHECK(!fresh(0, 1795000000000ULL));
    CHECK(!fresh(UINT64_MAX, 1));
    CHECK(fresh(120001, 1));
    CHECK(!fresh(120002, 1));
}

static void fragments()
{
    auto wire = unhex(VECTORS[0].wire);
    Packet original;
    CHECK(decode(bytes(wire), original) == Result::Ok);
    BleReassembly assembly;
    Frame out;
    for (int index : {1, 0}) {
        std::vector<uint8_t> payload(13);
        payload[0] = 42;
        write16(payload.data() + 8, uint16_t(index));
        write16(payload.data() + 10, 2);
        payload[12] = original.type;
        const size_t begin = index ? wire.size() / 2 : 0;
        const size_t end = index ? wire.size() : wire.size() / 2;
        payload.insert(payload.end(), wire.begin() + begin, wire.begin() + end);
        Frame fragmentWire;
        CHECK(encode(0x20, original.sender, nullptr, original.timestamp, 5, bytes(payload), {}, fragmentWire) == Result::Ok);
        Packet fragment;
        CHECK(decode(fragmentWire.bytes(), fragment) == Result::Ok);
        CHECK(assembly.accept(fragment, 100, out) == (index ? Result::Incomplete : Result::Ok));
    }
    CHECK(out.size == wire.size());
    CHECK(out.data[2] == 5);
    out.data[2] = wire[2];
    CHECK(equalConstantTime(out.bytes(), bytes(wire)));
}

static void malformedInputs()
{
    auto wire = unhex(VECTORS[0].wire);
    Packet packet;
    for (size_t size = 0; size < wire.size(); ++size)
        CHECK(decode({wire.data(), size}, packet) != Result::Ok);
    auto invalid = wire;
    invalid[11] |= 0x80;
    CHECK(decode(bytes(invalid), packet) == Result::Unsupported);
    invalid = wire;
    invalid[12] = 0xff;
    invalid[13] = 0xff;
    CHECK(decode(bytes(invalid), packet) == Result::Oversize);
    Frame output;
    invalid = wire;
    invalid[1] = 0x21;
    CHECK(relay(bytes(invalid), output) == Result::Policy);
    invalid = wire;
    invalid[11] |= 0x10;
    CHECK(relay(bytes(invalid), output) == Result::Policy);
    invalid = wire;
    invalid[2] = 1;
    CHECK(relay(bytes(invalid), output) == Result::Policy);
    for (const auto &vector : VECTORS) {
        if (std::string(vector.name) != "compressed")
            continue;
        invalid = unhex(vector.wire);
        CHECK(decode(bytes(invalid), packet) == Result::Ok);
        const size_t offset = packet.payload.data - invalid.data();
        invalid[offset] = 0xff;
        invalid[offset + 1] = 0xff;
        CHECK(decode(bytes(invalid), packet) == Result::Oversize);
        invalid[offset] = invalid[offset + 1] = 0;
        CHECK(decode(bytes(invalid), packet) == Result::Oversize);
    }
    std::mt19937 random(0xBC2026);
    for (size_t i = 0; i < 100000; ++i) {
        Frame mutated;
        mutated.size = random() % (MAX_FRAME + 1);
        for (size_t j = 0; j < mutated.size; ++j)
            mutated.data[j] = uint8_t(random());
        if (decode(mutated.bytes(), packet) == Result::Ok)
            CHECK(signingBytes(mutated.bytes(), output) == Result::Ok);
        size_t length = 0;
        wireFrameLength(mutated.bytes(), length);
        validUtf8(mutated.bytes());
    }
}

static Frame publicText(uint8_t senderByte, uint64_t timestamp, const char *text, bool signedFrame = true, bool toSomeone = false,
                        bool toEveryone = false)
{
    PeerId sender, everyone;
    sender.fill(senderByte);
    everyone.fill(0xff);
    std::array<uint8_t, 64> signature;
    signature.fill(0x5a);
    Frame frame;
    CHECK(encode(2, sender, toSomeone ? &sender : (toEveryone ? &everyone : nullptr), timestamp, 7, utf8(text),
                 signedFrame ? Bytes{signature.data(), signature.size()} : Bytes{}, frame) == Result::Ok);
    return frame;
}

static void history()
{
    // The coded set by hand, from the app's description: positions 3 and 7 with p = 2 are the deltas 3
    // and 4, written 0|10 and 0|11; position 22 alone is 21 >> 2 = 5 ones, a zero, then 01.
    const uint8_t near[] = {0x4c}, far[] = {0xf9};
    CHECK(syncFilterHolds(2, 16, {near, 1}, 3) && syncFilterHolds(2, 16, {near, 1}, 7));
    CHECK(!syncFilterHolds(2, 16, {near, 1}, 1) && !syncFilterHolds(2, 16, {near, 1}, 4) && !syncFilterHolds(2, 16, {near, 1}, 8));
    CHECK(syncFilterHolds(2, 64, {far, 1}, 22) && !syncFilterHolds(2, 64, {far, 1}, 21) && !syncFilterHolds(2, 64, {far, 1}, 23));
    // A position at or past the range ends the set; unusable parameters mean the phone holds nothing.
    CHECK(syncFilterHolds(2, 7, {near, 1}, 3) && !syncFilterHolds(2, 7, {near, 1}, 7));
    CHECK(!syncFilterHolds(0, 16, {near, 1}, 3) && !syncFilterHolds(33, 16, {near, 1}, 3) && !syncFilterHolds(2, 1, {near, 1}, 3));
    CHECK(!syncFilterHolds(2, 16, {}, 3));
    CHECK(gcsEncode({7, 3, 3}, 2) == std::vector<uint8_t>{0x4c} && gcsEncode({22}, 2) == std::vector<uint8_t>{0xf9});

    // Identifier and position computed apart, with another SHA-256: type 2, sender 01..08, this time, "oi".
    Packet packet;
    packet.type = 2;
    packet.sender = {1, 2, 3, 4, 5, 6, 7, 8};
    packet.timestamp = 1795000000000ULL;
    packet.payload = utf8("oi");
    SyncId id;
    syncId(crypto, packet, id);
    CHECK(std::vector<uint8_t>(id.begin(), id.end()) == unhex("a6090c7854e7a4a2c44e1e427c23650d"));
    CHECK(syncBucket(crypto, id, 3072) == 513 && syncBucket(crypto, id, 1) == 0);

    // The request: P, M and the set are required; a set over the limit and a cut field are refused.
    SyncRequest request;
    auto wire = syncRequest(crypto, {id}, 7, 1795000000123ULL, 3);
    CHECK(decodeSyncRequest(bytes(wire), request) == Result::Ok && request.p == 7 && request.m == 128 && request.messages &&
          request.since == 1795000000123ULL);
    CHECK(syncFilterHolds(request.p, request.m, request.filter, syncBucket(crypto, id, request.m)));
    wire = syncRequest(crypto, {}, 7, 0, 1);
    CHECK(decodeSyncRequest(bytes(wire), request) == Result::Ok && request.m == 1 && !request.messages && !request.filter.size);
    wire = syncRequest(crypto, {}, 7, 0, -1);
    CHECK(decodeSyncRequest(bytes(wire), request) == Result::Ok && request.messages);
    wire.pop_back();
    wire.pop_back();
    CHECK(decodeSyncRequest(bytes(wire), request) == Result::Malformed);
    wire = syncRequest(crypto, {}, 40);
    CHECK(decodeSyncRequest(bytes(wire), request) == Result::Malformed);
    std::vector<uint8_t> huge{1, 0, 1, 7, 2, 0, 4, 0, 0, 0, 9, 3, 4, 1};
    huge.resize(huge.size() + 1025, 0);
    CHECK(decodeSyncRequest(bytes(huge), request) == Result::Oversize);
    CHECK(decodeSyncRequest({}, request) == Result::Malformed);

    // The table keeps signed public messages, newest first, and lets the oldest go.
    const uint64_t start = 1795000000000ULL;
    History kept;
    Frame out;
    size_t cursor = 0;
    wire = syncRequest(crypto, {});
    CHECK(decodeSyncRequest(bytes(wire), request) == Result::Ok);
    CHECK(!kept.next(crypto, request, start, cursor, out) && kept.count(start) == 0);
    CHECK(!kept.keep(crypto, publicText(9, start, "sem assinatura", false).bytes()));
    CHECK(!kept.keep(crypto, publicText(9, start, "para uma pessoa", true, true).bytes()));
    {
        // The Android app writes public text to the broadcast address (all 0xFF), the recipient field present:
        // public all the same, and kept.
        Packet android;
        CHECK(decode(publicText(9, start, "para todos", true, false, true).bytes(), android) == Result::Ok &&
              android.directed() && !android.addressed());
        CHECK(decode(publicText(9, start, "para uma pessoa", true, true).bytes(), android) == Result::Ok &&
              android.directed() && android.addressed());
        History forEveryone;
        CHECK(forEveryone.keep(crypto, publicText(9, start, "para todos", true, false, true).bytes()) &&
              forEveryone.count(start) == 1);
    }
    CHECK(!kept.keep(crypto, publicText(9, start, std::string(HISTORY_FRAME, 'x').c_str()).bytes()));
    std::vector<SyncId> ids;
    for (size_t i = 0; i < BITCHAT_HISTORY_ENTRIES + 2; ++i) {
        const Frame frame = publicText(9, start + i * 1000, ("texto " + std::to_string(i)).c_str());
        CHECK(kept.keep(crypto, frame.bytes()));
        CHECK(decode(frame.bytes(), packet) == Result::Ok);
        syncId(crypto, packet, id);
        ids.push_back(id);
    }
    const uint64_t now = start + (BITCHAT_HISTORY_ENTRIES + 2) * 1000;
    CHECK(kept.count(now) == BITCHAT_HISTORY_ENTRIES);
    cursor = 0;
    size_t given = 0;
    while (kept.next(crypto, request, now, cursor, out)) {
        CHECK(decode(out.bytes(), packet) == Result::Ok && packet.ttl == 0 && packet.replay() && packet.signedPacket());
        // newest first, and the two oldest are gone
        CHECK(packet.timestamp == start + (BITCHAT_HISTORY_ENTRIES + 1 - given) * 1000);
        Frame canonical;
        // What the signature covers is the frame as it was kept.
        CHECK(signingBytes(out.bytes(), canonical) == Result::Ok);
        ++given;
    }
    CHECK(given == BITCHAT_HISTORY_ENTRIES);
    // A phone that holds the three newest gets the fourth first.
    wire = syncRequest(crypto, {ids[ids.size() - 1], ids[ids.size() - 2], ids[ids.size() - 3]});
    CHECK(decodeSyncRequest(bytes(wire), request) == Result::Ok);
    cursor = 0;
    CHECK(kept.next(crypto, request, now, cursor, out) && decode(out.bytes(), packet) == Result::Ok &&
          packet.timestamp == start + (BITCHAT_HISTORY_ENTRIES - 2) * 1000);
    // The cursor of the request leaves out what is older than the phone's own set.
    wire = syncRequest(crypto, {}, 7, now - 1500);
    CHECK(decodeSyncRequest(bytes(wire), request) == Result::Ok);
    cursor = 0;
    given = 0;
    while (kept.next(crypto, request, now, cursor, out))
        ++given;
    CHECK(given == 1);
    // A request for other kinds of packet gets nothing; six hours later nothing is offered.
    wire = syncRequest(crypto, {}, 7, 0, 1);
    CHECK(decodeSyncRequest(bytes(wire), request) == Result::Ok);
    cursor = 0;
    CHECK(!kept.next(crypto, request, now, cursor, out));
    wire = syncRequest(crypto, {});
    CHECK(decodeSyncRequest(bytes(wire), request) == Result::Ok);
    cursor = 0;
    CHECK(!kept.next(crypto, request, now + HISTORY_MS + 1, cursor, out) && kept.count(now + HISTORY_MS + 1) == 0);
    cursor = 0;
    CHECK(kept.next(crypto, request, now + HISTORY_MS - 5000, cursor, out));
    // A clock that went back does not show messages dated far ahead of it.
    cursor = 0;
    CHECK(!kept.next(crypto, request, start - 10 * FRESHNESS_MS, cursor, out));
}

int main()
{
    history();
    officialVectors();
    signatureRejections();
    identitiesAndText();
    writersKeepPlaces();
    queuesAndTime();
    fragments();
    malformedInputs();
    std::cout << "PASS: " << checks
              << " assertions; 19 official-client vectors; 100000 "
                 "malformed-input cases\n";
}
