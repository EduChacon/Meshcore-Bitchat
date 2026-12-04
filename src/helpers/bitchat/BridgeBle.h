#pragma once

#ifdef WITH_BITCHAT_BRIDGE
#include "BridgeCodec.h"
#include <cstdint>

class NimBLEServer;
namespace bitchat
{
constexpr uint16_t NO_LINK = 0xffff;
struct BleInput {
    Frame frame;
    uint16_t link = NO_LINK;
};
void bleAttach(NimBLEServer *server);
void bleDetach();
// Counts bleAttach() calls: a new count means a new Bluetooth server, after the stack was restarted.
uint32_t bleAttachments();
size_t bleBufferSize();
bool bleAllocateBuffers();
void bleReleaseBuffers();
void bleConnect(uint16_t handle);
void bleDisconnect(uint16_t handle);
// millis() when the connection now on `handle` opened; 0 when there is none.
uint32_t bleOpenedAt(uint16_t handle);
void bleConfigure(bool enabled, bool nativeWindow, bool economy);
// The scan response has 11 bytes left beside the companion service; a longer name is cut and sent as a short name.
void bleName(const char *name);
// False when the bridge is off, in the first minute (stock advertisement), or when the links left are only the
// one kept for the companion app: the caller then advertises the companion service alone.
bool bleAdvertise();
// The Bluetooth interface reports the link the companion app paired on (NO_LINK when none).
void bleAppLink(uint16_t handle);
// True once after the links left for Bitchat phones ran out or came back: the advertisement must be redone.
bool bleCrowdChanged();
bool bleReceive(BleInput &output);
bool bleBroadcast(Bytes frame, uint16_t exclude = NO_LINK);
// To one phone only, when it is subscribed and settled.
bool bleSendTo(Bytes frame, uint16_t handle);
void blePoll();
size_t bleSubscribers();
size_t bleListeners();
size_t blePhones();
size_t bleConnections();
size_t bleDescribe(char *out, size_t size);
void bleServicesChanged();
void bleDropConnections();
uint32_t bleDrops();
bool bleNeedsAnnouncement();
} // namespace bitchat
#endif
