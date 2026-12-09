// SPDX-License-Identifier: BSD-3-Clause
// Android audio backend for zalos-call-audio.
//
// The desktop engine shells out to parec/pacat over pipes. On Android there
// are no such tools, so Process::spawn intercepts those commands and returns
// an in-process "pseudo process": a pipe pair whose far end is served by an
// AAudio stream thread. Frames are the same 16 kHz mono s16le the engine
// expects, so dsp/jitter/opus code stays untouched.
#include "subprocess.h"

#include <aaudio/AAudio.h>
#include <dlfcn.h>

#include <atomic>
#include <cerrno>
#include <cstring>
#include <memory>
#include <string>
#include <thread>
#include <unistd.h>
#include <vector>

namespace zcall::audio {

namespace {

constexpr int kSampleRate = 16000;
constexpr int kChannelCount = 1;

struct Ring {
    std::vector<uint8_t> buf;
    size_t head{0}; // read pos
    size_t tail{0}; // write pos
    std::mutex lock;
    bool closed{false};

    explicit Ring(size_t bytes) : buf(bytes, 0) {}

    size_t write(const uint8_t* data, size_t n) {
        std::lock_guard<std::mutex> l(lock);
        size_t written = 0;
        while (written < n) {
            const size_t space = (head + buf.size() - tail - 1) % buf.size();
            if (space == 0) break;
            const size_t chunk = std::min(n - written, std::min(space, buf.size() - tail));
            std::memcpy(buf.data() + tail, data + written, chunk);
            tail = (tail + chunk) % buf.size();
            written += chunk;
        }
        return written;
    }

    size_t read(uint8_t* out, size_t n) {
        std::lock_guard<std::mutex> l(lock);
        size_t got = 0;
        while (got < n) {
            const size_t avail = (tail + buf.size() - head) % buf.size();
            if (avail == 0) break;
            const size_t chunk = std::min(n - got, std::min(avail, buf.size() - head));
            std::memcpy(out + got, buf.data() + head, chunk);
            head = (head + chunk) % buf.size();
            got += chunk;
        }
        return got;
    }
};

// Mic: AAudio input callback pushes frames into a ring; a writer thread moves
// them into the pipe so devices.cpp reads them like parec output.
struct MicPipe {
    int fd{-1};
    Ring ring{1 << 16};
    std::atomic<bool> stop{false};
    AAudioStream* stream{nullptr};

    static aaudio_data_callback_result_t inputCallback(AAudioStream* stream, void* userData, void* audioData, int32_t numFrames) {
        auto* self = static_cast<MicPipe*>(userData);
        if (self->stop.load()) return AAUDIO_CALLBACK_RESULT_STOP;
        self->ring.write(static_cast<uint8_t*>(audioData),
                         static_cast<size_t>(numFrames) * kChannelCount * sizeof(int16_t));
        return AAUDIO_CALLBACK_RESULT_CONTINUE;
    }
};

// Speaker: a reader thread pulls frames from the pipe into a ring; the AAudio
// output callback drains the ring (silence when empty, like pacat).
struct SpeakerPipe {
    int fd{-1};
    Ring ring{1 << 17};
    std::atomic<bool> stop{false};
    AAudioStream* stream{nullptr};
    std::thread reader;
    std::thread writer;

    static aaudio_data_callback_result_t outputCallback(AAudioStream* stream, void* userData, void* audioData, int32_t numFrames) {
        auto* self = static_cast<SpeakerPipe*>(userData);
        const size_t want = static_cast<size_t>(numFrames) * kChannelCount * sizeof(int16_t);
        const size_t got = self->ring.read(static_cast<uint8_t*>(audioData), want);
        if (got < want) std::memset(static_cast<uint8_t*>(audioData) + got, 0, want - got);
        return AAUDIO_CALLBACK_RESULT_CONTINUE;
    }
};

void writeAllOrDrop(int fd, const uint8_t* data, size_t n) {
    size_t off = 0;
    while (off < n) {
        const ssize_t w = ::write(fd, data + off, n - off);
        if (w > 0) {
            off += static_cast<size_t>(w);
            continue;
        }
        if (w < 0 && (errno == EINTR)) continue;
        return; // reader gone or error; drop
    }
}

} // namespace

std::unique_ptr<Process> Process::spawnAndroidAudio(const std::vector<std::string>& argv, const Options& options, std::string* error) {
    if (argv.empty()) return nullptr;
    const std::string& tool = argv[0];
    const bool isMic = tool == "parec" || tool == "parecord";
    const bool isSpeaker = tool == "pacat" || tool == "paplay" || tool == "aplay";
    if (!isMic && !isSpeaker) return nullptr;

    auto proc = std::unique_ptr<Process>(new Process);
    proc->m_pid = 0;
    proc->m_reaped = true;
    proc->m_virtual = true;

    if (isMic) {
        int fds[2];
        if (::pipe(fds) != 0) {
            if (error) *error = std::strerror(errno);
            return nullptr;
        }
        auto* mic = new MicPipe;
        mic->fd = fds[1];
        proc->m_out = fds[0];

        AAudioStreamBuilder* builder = nullptr;
        AAudio_createStreamBuilder(&builder);
        AAudioStreamBuilder_setDirection(builder, AAUDIO_DIRECTION_INPUT);
        AAudioStreamBuilder_setPerformanceMode(builder, AAUDIO_PERFORMANCE_MODE_LOW_LATENCY);
        AAudioStreamBuilder_setSampleRate(builder, kSampleRate);
        AAudioStreamBuilder_setChannelCount(builder, kChannelCount);
        AAudioStreamBuilder_setFormat(builder, AAUDIO_FORMAT_PCM_I16);
        AAudioStreamBuilder_setDataCallback(builder, MicPipe::inputCallback, mic);
        AAudioStreamBuilder_setErrorCallback(builder,
            [](AAudioStream*, void* userData, aaudio_result_t) {
                static_cast<MicPipe*>(userData)->stop.store(true);
            }, mic);
        aaudio_result_t result = AAudioStreamBuilder_openStream(builder, &mic->stream);
        AAudioStreamBuilder_delete(builder);
        if (result != AAUDIO_OK) {
            if (error) *error = AAudio_convertResultToText(result);
            ::close(fds[0]);
            ::close(fds[1]);
            delete mic;
            return nullptr;
        }
        AAudioStream_requestStart(mic->stream);

        std::thread([mic]() {
            std::vector<uint8_t> chunk(3200);
            while (!mic->stop.load()) {
                const size_t got = mic->ring.read(chunk.data(), chunk.size());
                if (got > 0) writeAllOrDrop(mic->fd, chunk.data(), got);
                else std::this_thread::sleep_for(std::chrono::milliseconds(10));
            }
            AAudioStream_requestStop(mic->stream);
            AAudioStream_close(mic->stream);
            ::close(mic->fd);
            delete mic;
        }).detach();
        return proc;
    }

    // Speaker
    int fds[2];
    if (::pipe(fds) != 0) {
        if (error) *error = std::strerror(errno);
        return nullptr;
    }
    auto* spk = new SpeakerPipe;
    spk->fd = fds[0];
    proc->m_in = fds[1];

    AAudioStreamBuilder* builder = nullptr;
    AAudio_createStreamBuilder(&builder);
    AAudioStreamBuilder_setDirection(builder, AAUDIO_DIRECTION_OUTPUT);
    AAudioStreamBuilder_setPerformanceMode(builder, AAUDIO_PERFORMANCE_MODE_LOW_LATENCY);
    AAudioStreamBuilder_setSampleRate(builder, kSampleRate);
    AAudioStreamBuilder_setChannelCount(builder, kChannelCount);
    AAudioStreamBuilder_setFormat(builder, AAUDIO_FORMAT_PCM_I16);
    // Route through the communication path (call volume slider, earpiece/speaker
    // follows AudioManager.setCommunicationDevice) instead of media playback.
    // Both builders are API 28+; resolve dynamically so the engine still builds
    // against the API 26 headers.
    if (void* lib = dlopen("libaaudio.so", RTLD_NOW | RTLD_GLOBAL)) {
        using SetUsageT = void (*)(AAudioStreamBuilder*, aaudio_usage_t);
        using SetContentTypeT = void (*)(AAudioStreamBuilder*, aaudio_content_type_t);
        if (auto setUsage = reinterpret_cast<SetUsageT>(dlsym(lib, "AAudioStreamBuilder_setUsage")))
            setUsage(builder, AAUDIO_USAGE_VOICE_COMMUNICATION);
        if (auto setContentType = reinterpret_cast<SetContentTypeT>(dlsym(lib, "AAudioStreamBuilder_setContentType")))
            setContentType(builder, AAUDIO_CONTENT_TYPE_SPEECH);
    }
    AAudioStreamBuilder_setDataCallback(builder, SpeakerPipe::outputCallback, spk);
    AAudioStreamBuilder_setErrorCallback(builder,
        [](AAudioStream*, void* userData, aaudio_result_t) {
            static_cast<SpeakerPipe*>(userData)->stop.store(true);
        }, spk);
    aaudio_result_t result = AAudioStreamBuilder_openStream(builder, &spk->stream);
    AAudioStreamBuilder_delete(builder);
    if (result != AAUDIO_OK) {
        if (error) *error = AAudio_convertResultToText(result);
        ::close(fds[0]);
        ::close(fds[1]);
        delete spk;
        return nullptr;
    }
    const aaudio_result_t startResult = AAudioStream_requestStart(spk->stream);
    fprintf(stderr, "[zcall-audio] speaker stream: open ok, start=%d (%s) state=%d dev=%d perf=%d buffersize=%d\n",
            int(startResult), AAudio_convertResultToText(startResult),
            int(AAudioStream_getState(spk->stream)), int(AAudioStream_getDeviceId(spk->stream)),
            int(AAudioStream_getPerformanceMode(spk->stream)), int(AAudioStream_getBufferSizeInFrames(spk->stream)));
    fflush(stderr);

    spk->reader = std::thread([spk]() {
        std::vector<uint8_t> chunk(3200);
        double lastWatch = 0;
        long long lastRead = -1;
        using Clock = std::chrono::steady_clock;
        while (!spk->stop.load()) {
            const ssize_t got = ::read(spk->fd, chunk.data(), chunk.size());
            if (got > 0) {
                size_t off = 0;
                while (off < size_t(got)) {
                    const size_t put = spk->ring.write(chunk.data() + off, size_t(got) - off);
                    if (put == 0) std::this_thread::sleep_for(std::chrono::milliseconds(5));
                    else off += put;
                }
            } else if (got == 0 || (got < 0 && errno != EINTR)) {
                break; // writer closed (end of call) or error
            }
            using Clock = std::chrono::steady_clock;
            const double now = std::chrono::duration<double>(Clock::now().time_since_epoch()).count();
            if (now - lastWatch >= 3) {
                lastWatch = now;
                const long long read = static_cast<long long>(AAudioStream_getFramesRead(spk->stream));
                fprintf(stderr, "[zcall-audio] speaker watch: state=%d framesRead=%lld (delta %lld) ringUsed=%zu\n",
                        int(AAudioStream_getState(spk->stream)), read, read - lastRead,
                        size_t((spk->ring.tail + spk->ring.buf.size() - spk->ring.head) % spk->ring.buf.size()));
                fflush(stderr);
                lastRead = read;
            }
        }
        spk->stop.store(true);
    });
    spk->reader.detach();
    return proc;
}

}
