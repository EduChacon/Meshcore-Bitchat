#pragma once
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <new>
#ifdef WITH_BITCHAT_BRIDGE
#ifdef BRIDGE_ALLOC_CAPS
// A board with PSRAM can keep every buffer of the bridge there (WadaMesh on the T-Deck), so the internal RAM
// stays for the Bluetooth stack, the Wi-Fi and the screen.
#include <esp_heap_caps.h>
#endif
namespace bitchat
{
// What the buffers below come from. ESP-IDF's free(), which delete calls, takes back memory of any heap.
inline void *bridgeAllocate(size_t size)
{
#ifdef BRIDGE_ALLOC_CAPS
    return heap_caps_malloc(size, BRIDGE_ALLOC_CAPS);
#else
    return ::operator new(size, std::nothrow);
#endif
}

void setupBootDiagnostics();
// ESP-IDF keeps one failed-allocation hook. The bridge registers this one, unless the host keeps its own
// (BRIDGE_HOST_ALLOC_HOOK) and calls it from there. It only prints from ROM: it never allocates.
void allocationFailed(size_t size, uint32_t caps, const char *function);
void bootDiagnostic(const char *stage);
bool memoryAvailable(size_t total, size_t largest);
void memoryRequest(const char *stage, size_t total, size_t largest);

template <typename T> bool allocateBuffer(std::unique_ptr<T> &buffer)
{
    if (buffer)
        return true;
    constexpr size_t overhead = 256;
    if (!memoryAvailable(sizeof(T) + overhead, std::max(sizeof(T) + overhead, size_t(8192))))
        return false;
    void *memory = bridgeAllocate(sizeof(T));
    buffer.reset(memory ? new (memory) T : nullptr);
    if (buffer && memoryAvailable(0, 8192))
        return true;
    buffer.reset();
    return false;
}

struct ByteDeleter {
    void operator()(uint8_t *bytes) const { ::operator delete(bytes); }
};
using ByteBuffer = std::unique_ptr<uint8_t, ByteDeleter>;

// Exact-size payloads keep a deep queue of short chat frames within the same heap budget.
inline bool allocateBytes(ByteBuffer &buffer, size_t size)
{
    constexpr size_t overhead = 64;
    buffer.reset();
    if (!size || !memoryAvailable(size + overhead, std::max(size + overhead, size_t(8192))))
        return false;
    buffer.reset(static_cast<uint8_t *>(bridgeAllocate(size)));
    if (buffer && memoryAvailable(0, 8192))
        return true;
    buffer.reset();
    return false;
}
} // namespace bitchat
#endif
