#include "android_media.hpp"
#include "media.hpp"

#include <aaudio/AAudio.h>
#include <android/native_window.h>
#include <media/NdkMediaCodec.h>
#include <media/NdkMediaFormat.h>
#include <chrono>
#include <cmath>
#include <cstring>
#include <limits>
#include <stdexcept>
#include <utility>

namespace uu {
namespace {
using Clock = std::chrono::steady_clock;
int64_t clockUs() {
    return std::chrono::duration_cast<std::chrono::microseconds>(Clock::now().time_since_epoch()).count();
}
using Window = std::shared_ptr<ANativeWindow>;
struct Surface {
    std::mutex mutex;
    Window window;
    uint64_t sequence = 0;
};
Surface &surfaces() { static Surface value; return value; }

class Bits {
    Bytes rbsp;
    size_t position = 0;
public:
    Bits(const uint8_t *bytes, size_t count) {
        unsigned zeros = 0;
        for (size_t i = 0; i < count; ++i) {
            if (zeros >= 2 && bytes[i] == 3) { zeros = 0; continue; }
            rbsp.push_back(bytes[i]);
            zeros = bytes[i] == 0 ? zeros + 1 : 0;
        }
    }
    void skip(size_t n) {
        if (n > rbsp.size() * 8 - position) throw std::invalid_argument("truncated SPS");
        position += n;
    }
    uint32_t read(unsigned n) {
        size_t start = position;
        skip(n);
        uint32_t value = 0;
        while (start < position) {
            value = (value << 1) | ((rbsp[start / 8] >> (7 - start % 8)) & 1);
            ++start;
        }
        return value;
    }
    uint32_t ue() {
        unsigned leading = 0;
        while (read(1) == 0)
            if (++leading > 30) throw std::invalid_argument("invalid Golomb code");
        return ((1u << leading) - 1) + read(leading);
    }
    int32_t se() {
        const uint32_t code = ue();
        return (code & 1) ? int32_t((code + 1) / 2) : -int32_t(code / 2);
    }
};
struct Dimensions { int width, height; };
Dimensions checkedDimensions(int64_t width, int64_t height) {
    if (width < 1 || width > 8192 || height < 1 || height > 8192)
        throw std::invalid_argument("invalid video dimensions");
    return {int(width), int(height)};
}
bool extendedProfile(uint32_t profile) {
    switch (profile) {
    case 44: case 83: case 86: case 100: case 110: case 118: case 122: case 128:
    case 134: case 135: case 138: case 139: case 144: case 244: return true;
    default: return false;
    }
}
Dimensions parseSps(const uint8_t *nal, size_t size, bool hevc) {
    const size_t header = hevc ? 2 : 1;
    if (size <= header || size > 65536) throw std::invalid_argument("invalid SPS length");
    Bits b(nal + header, size - header);
    uint32_t chroma = 1;
    int64_t width = 0, height = 0;
    unsigned frameFactor = 1;
    if (hevc) {
        b.skip(4);
        const unsigned sublayers = b.read(3);
        if (sublayers > 6) throw std::invalid_argument("invalid HEVC sublayers");
        b.skip(1 + 96);
        unsigned profiles[7]{}, levels[7]{};
        for (unsigned i = 0; i < sublayers; ++i) {
            profiles[i] = b.read(1);
            levels[i] = b.read(1);
        }
        if (sublayers) b.skip(2 * (8 - sublayers));
        for (unsigned i = 0; i < sublayers; ++i) {
            if (profiles[i]) b.skip(88);
            if (levels[i]) b.skip(8);
        }
        b.ue();
        chroma = b.ue();
        if (chroma == 3 && b.read(1)) chroma = 0;
        width = b.ue();
        height = b.ue();
    } else {
        const unsigned profile = b.read(8);
        b.skip(16);
        b.ue();
        if (extendedProfile(profile)) {
            chroma = b.ue();
            if (chroma > 3) throw std::invalid_argument("invalid chroma");
            const unsigned matrices = chroma == 3 ? 12 : 8;
            if (chroma == 3 && b.read(1)) chroma = 0;
            b.ue(); b.ue(); b.skip(1);
            if (b.read(1)) {
                for (unsigned i = 0; i < matrices; ++i) {
                    if (!b.read(1)) continue;
                    int last = 8, next = 8;
                    for (unsigned j = 0; j < (i < 6 ? 16u : 64u); ++j) {
                        if (next) next = (last + b.se() + 256) & 255;
                        if (next) last = next;
                    }
                }
            }
        }
        b.ue();
        const unsigned order = b.ue();
        if (order == 0) b.ue();
        else if (order == 1) {
            b.skip(1); b.se(); b.se();
            const unsigned offsets = b.ue();
            if (offsets > 255) throw std::invalid_argument("invalid POC");
            for (unsigned i = 0; i < offsets; ++i) b.se();
        } else if (order != 2) throw std::invalid_argument("invalid POC type");
        b.ue(); b.skip(1);
        width = (int64_t(b.ue()) + 1) * 16;
        height = (int64_t(b.ue()) + 1) * 16;
        frameFactor = 2 - b.read(1);
        height *= frameFactor;
        if (frameFactor == 2) b.skip(1);
        b.skip(1);
    }
    if (chroma > 3) throw std::invalid_argument("invalid chroma");
    if (b.read(1)) {
        const int64_t left = b.ue(), right = b.ue(), top = b.ue(), bottom = b.ue();
        width -= (left + right) * (chroma == 1 || chroma == 2 ? 2 : 1);
        height -= (top + bottom) * (chroma == 1 ? 2 : 1) * frameFactor;
    }
    return checkedDimensions(width, height);
}

struct ParameterSets {
    Bytes vps, sps, pps;
    Dimensions dims{};
    bool ready(bool hevc) const { return dims.width > 0 && !pps.empty() && (!hevc || !vps.empty()); }
    // Store parameter sets with four-byte Annex B prefixes as required by MediaCodec.
    bool update(const uint8_t *nal, size_t size, int type, bool hevc) {
        Bytes *set = nullptr;
        if (type == (hevc ? 33 : 7)) set = &sps;
        else if (type == (hevc ? 34 : 8)) set = &pps;
        else if (hevc && type == 32) set = &vps;
        if (!set || size > 65536) return false;
        if (set->size() == size + 4 && std::memcmp(set->data() + 4, nal, size) == 0) return false;
        if (set == &sps) dims = parseSps(nal, size, hevc);
        *set = {0, 0, 0, 1};
        set->insert(set->end(), nal, nal + size);
        return true;
    }
};
struct UnitInfo { bool key = false, changed = false; };
UnitInfo inspectUnit(const Bytes &unit, bool hevc, ParameterSets &sets) {
    UnitInfo info;
    size_t begin = 0, zeros = 0;
    auto inspect = [&](size_t end) {
        if (!begin || end <= begin || (hevc && end - begin < 2)) return;
        const int type = hevc ? (unit[begin] >> 1) & 63 : unit[begin] & 31;
        info.key |= hevc ? type >= 16 && type <= 21 : type == 5;
        info.changed |= sets.update(unit.data() + begin, end - begin, type, hevc);
    };
    for (size_t i = 0; i < unit.size(); ++i) {
        if (unit[i] == 0) { ++zeros; continue; }
        if (unit[i] == 1 && zeros >= 2) { inspect(i - zeros); begin = i + 1; }
        zeros = 0;
    }
    inspect(unit.size() - zeros);
    return info;
}

struct FormatDelete { void operator()(AMediaFormat *f) const { AMediaFormat_delete(f); } };
using Format = std::unique_ptr<AMediaFormat, FormatDelete>;
struct Codec {
    AMediaCodec *p = nullptr;
    bool started = false;
    ~Codec() { close(); }
    void close() {
        if (p) {
            if (started) AMediaCodec_stop(p);
            AMediaCodec_delete(p);
        }
        p = nullptr;
        started = false;
    }
    bool open(const char *mime, AMediaFormat *format, ANativeWindow *window) {
        close();
        p = AMediaCodec_createDecoderByType(mime);
        started = p && AMediaCodec_configure(p, format, window, nullptr, 0) == AMEDIA_OK &&
                  AMediaCodec_start(p) == AMEDIA_OK;
        if (!started) close();
        return started;
    }
    bool submit(const Bytes &bytes, uint64_t pts) {
        const ssize_t index = AMediaCodec_dequeueInputBuffer(p, 3000);
        if (index < 0) return false;
        size_t cap = 0;
        uint8_t *dst = AMediaCodec_getInputBuffer(p, size_t(index), &cap);
        if (!dst || bytes.size() > cap) return false;
        std::memcpy(dst, bytes.data(), bytes.size());
        return AMediaCodec_queueInputBuffer(p, size_t(index), 0, bytes.size(), pts, 0) == AMEDIA_OK;
    }
};
class Speaker {
    AAudioStream *stream = nullptr;
    int rate = 48000, channels = 2, encoding = 2;
    // Single codec worker produces PCM; AAudio's real-time callback consumes it.
    // The callback only copies samples, never allocates, locks, or calls a codec.
    std::array<int16_t, 16384> pcm{};
    std::atomic<uint32_t> produced{0}, consumed{0};
    static aaudio_data_callback_result_t play(AAudioStream *, void *user, void *dst, int32_t frames) {
        auto &s = *static_cast<Speaker *>(user);
        auto *out = static_cast<int16_t *>(dst);
        const uint32_t count = uint32_t(frames) * s.channels;
        const uint32_t start = s.consumed.load(std::memory_order_relaxed);
        const uint32_t available = s.produced.load(std::memory_order_acquire) - start;
        const uint32_t take = std::min(count, available);
        for (uint32_t i = 0; i < take; ++i) out[i] = s.pcm[(start + i) % s.pcm.size()];
        std::fill(out + take, out + count, 0);
        s.consumed.store(start + take, std::memory_order_release);
        return AAUDIO_CALLBACK_RESULT_CONTINUE;
    }
    int64_t retryAfter = 0;
public:
    ~Speaker() { close(); }
    void close() {
        if (stream) { AAudioStream_requestStop(stream); AAudioStream_close(stream); stream = nullptr; }
        produced.store(0); consumed.store(0);
    }
    void setFormat(AMediaFormat *format) {
        close();
        int32_t sr = 48000, count = 2, enc = 2;
        AMediaFormat_getInt32(format, "sample-rate", &sr);
        AMediaFormat_getInt32(format, "channel-count", &count);
        AMediaFormat_getInt32(format, "pcm-encoding", &enc);
        rate = sr; channels = count; encoding = enc;
        retryAfter = 0;
    }
    bool write(const uint8_t *bytes, size_t size, int volume) {
        if (rate < 8000 || rate > 192000 || channels < 1 || channels > 2 || (encoding != 2 && encoding != 4)) return false;
        if (stream && AAudioStream_getState(stream) == AAUDIO_STREAM_STATE_DISCONNECTED) close();
        if (!stream) {
            if (clockUs() < retryAfter) return false;
            retryAfter = clockUs() + 1000000;
            AAudioStreamBuilder *builder = nullptr;
            if (AAudio_createStreamBuilder(&builder) != AAUDIO_OK) return false;
            AAudioStreamBuilder_setDirection(builder, AAUDIO_DIRECTION_OUTPUT);
            AAudioStreamBuilder_setPerformanceMode(builder, AAUDIO_PERFORMANCE_MODE_LOW_LATENCY);
            AAudioStreamBuilder_setSharingMode(builder, AAUDIO_SHARING_MODE_SHARED);
            AAudioStreamBuilder_setFormat(builder, AAUDIO_FORMAT_PCM_I16);
            AAudioStreamBuilder_setSampleRate(builder, rate);
            AAudioStreamBuilder_setChannelCount(builder, channels);
            AAudioStreamBuilder_setDataCallback(builder, play, this);
            const auto result = AAudioStreamBuilder_openStream(builder, &stream);
            AAudioStreamBuilder_delete(builder);
            if (result != AAUDIO_OK || !stream || AAudioStream_requestStart(stream) != AAUDIO_OK) { close(); return false; }
        }
        const uint32_t samples = uint32_t(size / (encoding == 4 ? 4 : 2));
        const uint32_t start = produced.load(std::memory_order_relaxed);
        const uint32_t used = start - consumed.load(std::memory_order_acquire);
        if (used > pcm.size() || samples > pcm.size() - used || samples % channels) return false;
        for (size_t i = 0; i < samples; ++i) {
            if (encoding == 4) {
                float x;
                std::memcpy(&x, bytes + i * 4, sizeof(x));
                pcm[(start + i) % pcm.size()] = int16_t(std::lround(std::clamp(x, -1.0f, 1.0f) * (32767.0f * volume / 100.0f)));
            } else {
                int16_t x;
                std::memcpy(&x, bytes + i * 2, sizeof(x));
                pcm[(start + i) % pcm.size()] = int16_t(int(x) * volume / 100);
            }
        }
        produced.store(start + samples, std::memory_order_release);
        return true;
    }
};
struct RtpTime {
    std::optional<uint32_t> last;
    int64_t elapsed = 0;
    uint64_t pts(std::optional<uint32_t> ts, int hz) {
        if (!ts) return uint64_t(clockUs());
        if (last) elapsed += int32_t(*ts - *last);
        else elapsed = hz; // leave headroom for reordered initial access units
        last = ts;
        return uint64_t(std::max<int64_t>(0, elapsed) * 1000000 / hz);
    }
};
struct AccessUnit {
    Bytes data;
    uint64_t generation;
    std::optional<uint32_t> timestamp;
    bool video, hevc;
    std::optional<bool> key;
};
} // namespace

void androidSetVideoSurface(ANativeWindow *window) {
    auto &surface = surfaces();
    std::lock_guard lock(surface.mutex);
    if (surface.window.get() == window) return;
    if (window) ANativeWindow_acquire(window);
    surface.window = window ? Window(window, ANativeWindow_release) : Window{};
    ++surface.sequence;
}
struct Media::Impl {
    std::atomic<uint64_t> epoch{1};
    std::atomic<bool> needKey{true};
    std::atomic<int> volume{100}, delayMs{0};
    std::mutex mutex;
    std::condition_variable wake;
    std::deque<AccessUnit> pending;
    size_t queuedBytes = 0;
    bool stop = false, queueDiscontinuity = false;
    MediaStats report;
    std::string videoState = "等待视频", audioState;
    int64_t lastFrameUs = 0;

    // Codec and audio resources are confined to the decode thread.
    Window target;
    uint64_t surfaceSeq = 0, activeEpoch = 0;
    Codec video, audio;
    Speaker speaker;
    ParameterSets sets;
    bool hevc = false;
    RtpTime videoTime, audioTime;
    int64_t fpsStartUs = 0, audioRetryUs = 0, videoRetryUs = 0;
    int fpsFrames = 0;
    std::thread worker;

    Impl() : worker([this] { loop(); }) {}
    ~Impl() {
        { std::lock_guard lock(mutex); stop = true; }
        wake.notify_one();
        worker.join();
    }
    void enqueue(AccessUnit unit) {
        std::lock_guard lock(mutex);
        if (stop || unit.generation != epoch.load()) return;
        if (pending.size() >= 48 || queuedBytes + unit.data.size() > 8 * 1024 * 1024) {
            for (const auto &p : pending) report.droppedFrames += p.video;
            pending.clear();
            queuedBytes = 0;
            queueDiscontinuity = true;
        }
        queuedBytes += unit.data.size();
        if (unit.video) {
            ++report.auCount;
            report.auBytesTotal += unit.data.size();
            report.auMaxBytes = std::max<uint64_t>(report.auMaxBytes, unit.data.size());
        }
        pending.push_back(std::move(unit));
        report.queueHighFrames = std::max<uint64_t>(report.queueHighFrames, pending.size());
        report.queueHighBytes = std::max<uint64_t>(report.queueHighBytes, queuedBytes);
        wake.notify_one();
    }
    void videoProblem(const char *reason) {
        video.close();
        std::lock_guard lock(mutex);
        if (activeEpoch != epoch.load()) return;
        ++report.decodeErrors;
        ++report.droppedFrames;
        videoState = reason;
        needKey.store(true);
    }
    void audioProblem(const char *reason) {
        std::lock_guard lock(mutex);
        if (activeEpoch == epoch.load()) audioState = reason;
    }
    void refreshSurface() {
        Window next;
        {
            auto &s = surfaces();
            std::lock_guard lock(s.mutex);
            if (surfaceSeq == s.sequence) return;
            surfaceSeq = s.sequence;
            next = s.window;
        }
        video.close();
        target = std::move(next);
        videoRetryUs = 0;
        needKey.store(true);
    }
    bool startVideo() {
        Format fmt(AMediaFormat_new());
        if (!fmt) return false;
        const char *mime = hevc ? "video/hevc" : "video/avc";
        AMediaFormat_setString(fmt.get(), "mime", mime);
        AMediaFormat_setInt32(fmt.get(), "width", sets.dims.width);
        AMediaFormat_setInt32(fmt.get(), "height", sets.dims.height);
        AMediaFormat_setInt32(fmt.get(), "max-input-size", 4 * 1024 * 1024);
        if (hevc) {
            Bytes csd = sets.vps;
            csd.insert(csd.end(), sets.sps.begin(), sets.sps.end());
            csd.insert(csd.end(), sets.pps.begin(), sets.pps.end());
            AMediaFormat_setBuffer(fmt.get(), "csd-0", csd.data(), csd.size());
        } else {
            AMediaFormat_setBuffer(fmt.get(), "csd-0", sets.sps.data(), sets.sps.size());
            AMediaFormat_setBuffer(fmt.get(), "csd-1", sets.pps.data(), sets.pps.size());
        }
        return video.open(mime, fmt.get(), target.get());
    }
    void feedVideo(const AccessUnit &unit) {
        if (unit.hevc != hevc) { video.close(); sets = {}; hevc = unit.hevc; videoRetryUs = 0; }
        UnitInfo info;
        try { info = inspectUnit(unit.data, hevc, sets); }
        catch (const std::invalid_argument &) { videoProblem("无效的视频参数"); return; }
        const bool key = unit.key.value_or(info.key);
        if (key) {
            std::lock_guard lock(mutex);
            if (activeEpoch != epoch.load()) return;
            ++report.keyframeCount;
        }
        if (info.changed) { video.close(); videoRetryUs = 0; }
        if (!target) return;
        if (!video.p) {
            if (!key || !sets.ready(hevc) || clockUs() < videoRetryUs) {
                needKey.store(true);
                return;
            }
            if (!startVideo()) {
                videoRetryUs = clockUs() + 1000000;
                videoProblem("MediaCodec 无法启动视频解码");
                return;
            }
            std::lock_guard lock(mutex);
            if (activeEpoch != epoch.load()) return;
            report.codec = hevc ? "H.265" : "H.264";
            report.decoder = "Android MediaCodec";
            report.width = sets.dims.width;
            report.height = sets.dims.height;
            videoState = "等待首帧";
        }
        if (!video.submit(unit.data, videoTime.pts(unit.timestamp, 90000))) videoProblem("等待视频关键帧");
    }
    void feedAudio(const AccessUnit &unit) {
        if (!audio.p) {
            if (clockUs() < audioRetryUs) return;
            audioRetryUs = clockUs() + 1000000;
            Format fmt(AMediaFormat_new());
            if (!fmt) return;
            // RTP depacketization already removed headers: one complete Opus payload.
            // RFC 7845 explicit stereo (mapping family 0), no file pre-skip for live RTP.
            uint8_t header[19] = {'O','p','u','s','H','e','a','d',1,2,0,0,0x80,0xbb,0,0,0,0,0};
            int64_t preSkipNs = 0, seekPrerollNs = 80000000;
            AMediaFormat_setString(fmt.get(), "mime", "audio/opus");
            AMediaFormat_setInt32(fmt.get(), "channel-count", 2);
            AMediaFormat_setInt32(fmt.get(), "sample-rate", 48000);
            AMediaFormat_setInt32(fmt.get(), "pcm-encoding", 2);
            AMediaFormat_setBuffer(fmt.get(), "csd-0", header, sizeof(header));
            AMediaFormat_setBuffer(fmt.get(), "csd-1", &preSkipNs, sizeof(preSkipNs));
            AMediaFormat_setBuffer(fmt.get(), "csd-2", &seekPrerollNs, sizeof(seekPrerollNs));
            if (!audio.open("audio/opus", fmt.get(), nullptr)) { audioProblem("Opus 解码不可用"); return; }
        }
        if (!audio.submit(unit.data, audioTime.pts(unit.timestamp, 48000))) {
            audio.close();
            audioProblem("等待下一段音频");
        }
    }
    void outputFormat(Codec &codec, bool isVideo) {
        Format fmt(AMediaCodec_getOutputFormat(codec.p));
        if (!fmt) return;
        if (!isVideo) { speaker.setFormat(fmt.get()); return; }
        int32_t width = 0, height = 0, left, top, right, bottom;
        if (!AMediaFormat_getInt32(fmt.get(), "width", &width) ||
            !AMediaFormat_getInt32(fmt.get(), "height", &height)) return;
        if (AMediaFormat_getRect(fmt.get(), "crop", &left, &top, &right, &bottom) &&
            left >= 0 && top >= 0 && right >= left && bottom >= top && right < width && bottom < height) {
            width = right - left + 1; height = bottom - top + 1;
        } else if (width >= sets.dims.width && height >= sets.dims.height) {
            width = sets.dims.width; height = sets.dims.height;
        }
        std::lock_guard lock(mutex);
        if (activeEpoch == epoch.load()) { report.width = width; report.height = height; }
    }
    void drain(Codec &codec, bool isVideo) {
        if (!codec.p) return;
        for (unsigned i = 0; i < 32; ++i) {
            AMediaCodecBufferInfo info{};
            const ssize_t index = AMediaCodec_dequeueOutputBuffer(codec.p, &info, 0);
            if (index == AMEDIACODEC_INFO_TRY_AGAIN_LATER) break;
            if (index == AMEDIACODEC_INFO_OUTPUT_FORMAT_CHANGED) { outputFormat(codec, isVideo); continue; }
            if (index == AMEDIACODEC_INFO_OUTPUT_BUFFERS_CHANGED) continue;
            if (index < 0) {
                if (isVideo) videoProblem("视频解码中断，等待关键帧");
                else { audio.close(); audioProblem("音频解码中断"); }
                break;
            }
            if (isVideo) {
                // Surface decoders may not expose a readable output buffer.
                std::lock_guard lock(mutex);
                const bool display = activeEpoch == epoch.load() && info.size > 0 &&
                                     !(info.flags & AMEDIACODEC_BUFFER_FLAG_CODEC_CONFIG);
                const int delay = delayMs.load();
                const auto result = display && delay > 0
                    ? AMediaCodec_releaseOutputBufferAtTime(codec.p, size_t(index), (clockUs() + int64_t(delay) * 1000) * 1000)
                    : AMediaCodec_releaseOutputBuffer(codec.p, size_t(index), display);
                if (result == AMEDIA_OK && display) {
                    ++report.decodedTotal; ++report.nativePublished; ++report.publishedTotal;
                    lastFrameUs = clockUs();
                    if (!fpsStartUs) fpsStartUs = lastFrameUs;
                    ++fpsFrames;
                    if (lastFrameUs - fpsStartUs >= 1000000) {
                        report.fps = fpsFrames * 1000000.0 / (lastFrameUs - fpsStartUs);
                        fpsFrames = 0; fpsStartUs = lastFrameUs;
                    }
                    videoState = "视频播放中";
                }
            } else {
                size_t capacity = 0;
                const uint8_t *out = AMediaCodec_getOutputBuffer(codec.p, size_t(index), &capacity);
                if (activeEpoch == epoch.load() && out && info.offset >= 0 && info.size > 0 &&
                    size_t(info.offset) <= capacity && size_t(info.size) <= capacity - size_t(info.offset)) {
                    audioProblem(speaker.write(out + info.offset, info.size, volume.load()) ? "声音播放中" : "音频输出未就绪");
                }
                AMediaCodec_releaseOutputBuffer(codec.p, size_t(index), false);
            }
        }
    }
    void loop() {
        for (;;) {
            std::optional<AccessUnit> unit;
            uint64_t desiredEpoch;
            bool discontinuity;
            {
                std::unique_lock lock(mutex);
                wake.wait_for(lock, std::chrono::milliseconds(video.p || audio.p ? 6 : 100), [&]{
                    return stop || !pending.empty() || activeEpoch != epoch.load();
                });
                if (stop) return;
                desiredEpoch = epoch.load();
                discontinuity = std::exchange(queueDiscontinuity, false);
                if (!pending.empty()) {
                    queuedBytes -= pending.front().data.size();
                    unit = std::move(pending.front()); pending.pop_front();
                }
            }
            if (activeEpoch != desiredEpoch) {
                video.close(); audio.close(); speaker.close();
                sets = {}; videoTime = {}; audioTime = {}; videoRetryUs = audioRetryUs = 0;
                fpsStartUs = 0; fpsFrames = 0;
                activeEpoch = desiredEpoch;
            } else if (discontinuity) {
                video.close(); audio.close();
                needKey.store(true);
            }
            refreshSurface();
            drain(video, true); drain(audio, false);
            if (unit && unit->generation == desiredEpoch && desiredEpoch == epoch.load()) {
                if (unit->video) feedVideo(*unit);
                else feedAudio(*unit);
            }
        }
    }
};

Media::Media() : impl_(std::make_unique<Impl>()) {}
Media::~Media() = default;
void Media::video(const uint8_t *data, size_t size, uint64_t generation, std::optional<uint32_t> ts,
                  bool hevc, std::optional<bool> key) {
    if (!data || !size || size > 4 * 1024 * 1024 || generation != impl_->epoch.load()) return;
    impl_->enqueue({Bytes(data, data + size), generation, ts, true, hevc, key});
}
void Media::video(Bytes data, uint64_t generation, std::optional<uint32_t> ts, bool hevc, bool key) {
    if (data.empty() || data.size() > 4 * 1024 * 1024) return;
    impl_->enqueue({std::move(data), generation, ts, true, hevc, key});
}
void Media::audio(const uint8_t *data, size_t size, uint64_t generation, std::optional<uint32_t> ts) {
    if (!data || !size || size > 4096 || generation != impl_->epoch.load()) return;
    impl_->enqueue({Bytes(data, data + size), generation, ts, false, false, {}});
}
void Media::reset() {
    std::lock_guard lock(impl_->mutex);
    ++impl_->epoch;
    impl_->pending.clear(); impl_->queuedBytes = 0;
    impl_->report = {}; impl_->report.epoch = impl_->epoch.load();
    impl_->lastFrameUs = 0; impl_->videoState = "等待视频"; impl_->audioState.clear();
    impl_->needKey.store(true); impl_->wake.notify_one();
}
uint64_t Media::generation() const { return impl_->epoch.load(); }
void Media::setPlayoutDelay(int ms) { impl_->delayMs.store(std::clamp(ms, 0, 250)); }
void Media::setVolume(int pct) { impl_->volume.store(std::clamp(pct, 0, 100)); }
void Media::setNativeOutput(bool) {}
void Media::setYuvOutput(bool) {}
void Media::logAudioState() {}
bool Media::takeKeyframeRequest() { return impl_->needKey.exchange(false); }
uint64_t Media::keyframeCount() { std::lock_guard lock(impl_->mutex); return impl_->report.keyframeCount; }
int64_t Media::frameAgeMs() {
    std::lock_guard lock(impl_->mutex);
    return impl_->lastFrameUs ? (clockUs() - impl_->lastFrameUs) / 1000 : (int64_t(1) << 40);
}
MediaStats Media::stats() {
    std::lock_guard lock(impl_->mutex);
    MediaStats result = impl_->report;
    result.epoch = impl_->epoch.load();
    result.inputQueued = int(impl_->pending.size());
    result.playoutDelayMs = impl_->delayMs.load();
    return result;
}
Picture Media::picture(uint64_t after, int) {
    std::lock_guard lock(impl_->mutex);
    Picture result;
    if (impl_->report.publishedTotal > after) {
        result.width = impl_->report.width; result.height = impl_->report.height;
        result.serial = impl_->report.publishedTotal;
    }
    return result;
}
std::string Media::status() {
    std::lock_guard lock(impl_->mutex);
    return impl_->audioState.empty() ? impl_->videoState : impl_->videoState + " · " + impl_->audioState;
}
} // namespace uu
