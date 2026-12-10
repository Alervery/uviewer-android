#pragma once
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>

namespace uu {
// Worker-owned microphone; no recording starts until the desktop accepts it.
class HeadsetCapture {
public:
    using Send = std::function<bool(const uint8_t *, size_t)>;
    HeadsetCapture();
    ~HeadsetCapture();
    static bool available() noexcept;
    bool start();
    bool setInputForced(bool enabled);
    void stop() noexcept;
    bool active() const noexcept { return impl_ != nullptr; }
    uint64_t routeRevision() const noexcept { return routeRevision_; }
    bool pump(const Send &send);
    int level() const noexcept;
private:
    struct Impl;
    uint64_t routeRevision_=0;
    std::unique_ptr<Impl> impl_;
    bool inputForced_=false;
};
}
