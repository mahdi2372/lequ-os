#pragma once
#include <atomic>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace lequ {

struct AudioBands {
    float bass = 0.0f;
    float mid = 0.0f;
    float high = 0.0f;
};

struct AppAudioSessionInfo {
    unsigned long pid = 0;
    std::wstring name;
    float volume = 1.0f;
    bool muted = false;
};

struct NowPlayingInfo {
    bool valid = false;
    bool isPlaying = false;
    std::wstring title;
    std::wstring artist;
};

class AudioEngine {
public:
    AudioEngine() = default;
    ~AudioEngine();

    void Init(bool enableLoopback);
    void Shutdown();
    void SetLoopbackEnabled(bool enabled);

    AudioBands GetBands() const;

    // Synthesized in-memory glass acoustics (zero external WAV files)
    void PlayBootChime(bool enabled);
    void PlayGlassClick(bool enabled);
    void PlaySoftWhoosh(bool enabled);

    // Master Volume (0..1)
    float GetMasterVolume() const;
    void SetMasterVolume(float v);
    bool IsMasterMuted() const;
    void SetMasterMuted(bool m);

    // Per-App Volume Mixer (IAudioSessionManager2)
    std::vector<AppAudioSessionInfo> EnumerateAppSessions() const;
    bool SetAppSessionVolume(unsigned long pid, float v);
    bool SetAppSessionMuted(unsigned long pid, bool muted);

    // Windows SMTC Now Playing (non-blocking: polled on MTA worker thread)
    NowPlayingInfo GetNowPlaying() const;
    void MediaPlayPause();
    void MediaNext();
    void MediaPrev();

private:
    void LoopbackThreadProc();
    void MediaThreadProc();
    void BuildSoundsOnce();

    std::vector<uint8_t> wavChime_;
    std::vector<uint8_t> wavClick_;
    std::vector<uint8_t> wavWhoosh_;
    bool soundsBuilt_ = false;

    std::atomic<bool> running_{ false };
    std::atomic<bool> loopbackEnabled_{ false };
    std::atomic<float> bass_{ 0.0f };
    std::atomic<float> mid_{ 0.0f };
    std::atomic<float> high_{ 0.0f };
    std::thread loopbackThread_;
    std::thread mediaThread_;

    mutable std::mutex mediaMtx_;
    NowPlayingInfo nowPlaying_{};
};

} // namespace lequ
