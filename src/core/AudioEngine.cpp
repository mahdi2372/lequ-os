#include "AudioEngine.hpp"
#include "WindowGlassifier.hpp"
#include <windows.h>
#include <unknwn.h>
#include <mmsystem.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <endpointvolume.h>
#include <audiopolicy.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Media.Control.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <cwctype>

namespace lequ {

namespace {

std::vector<uint8_t> MakePcmWav(const std::vector<float>& samples, uint32_t sampleRate = 44100) {
    const uint32_t dataBytes = static_cast<uint32_t>(samples.size() * sizeof(int16_t));
    std::vector<uint8_t> out(44 + dataBytes);

    auto writeU32 = [&](size_t off, uint32_t v) {
        out[off + 0] = static_cast<uint8_t>(v & 0xFF);
        out[off + 1] = static_cast<uint8_t>((v >> 8) & 0xFF);
        out[off + 2] = static_cast<uint8_t>((v >> 16) & 0xFF);
        out[off + 3] = static_cast<uint8_t>((v >> 24) & 0xFF);
    };
    auto writeU16 = [&](size_t off, uint16_t v) {
        out[off + 0] = static_cast<uint8_t>(v & 0xFF);
        out[off + 1] = static_cast<uint8_t>((v >> 8) & 0xFF);
    };

    std::memcpy(out.data(), "RIFF", 4);
    writeU32(4, 36 + dataBytes);
    std::memcpy(out.data() + 8, "WAVE", 4);
    std::memcpy(out.data() + 12, "fmt ", 4);
    writeU32(16, 16);
    writeU16(20, 1); // PCM
    writeU16(22, 1); // Mono
    writeU32(24, sampleRate);
    writeU32(28, sampleRate * 2);
    writeU16(32, 2);
    writeU16(34, 16);
    std::memcpy(out.data() + 36, "data", 4);
    writeU32(40, dataBytes);

    for (size_t i = 0; i < samples.size(); ++i) {
        int32_t s = static_cast<int32_t>(std::clamp(samples[i], -1.0f, 1.0f) * 32000.0f);
        writeU16(44 + i * 2, static_cast<uint16_t>(static_cast<int16_t>(s)));
    }
    return out;
}

std::wstring CleanProcDisplayName(const std::wstring& exeName) {
    if (exeName.empty()) return L"System Audio";
    std::wstring s = exeName;
    if (s.size() > 4 && s.substr(s.size() - 4) == L".exe") {
        s.resize(s.size() - 4);
    }
    if (!s.empty()) s[0] = static_cast<wchar_t>(std::towupper(s[0]));
    return s;
}

std::wstring GetProcessNameByPid(DWORD pid) {
    HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!h) return {};
    wchar_t path[MAX_PATH]{};
    DWORD len = MAX_PATH;
    std::wstring res;
    if (QueryFullProcessImageNameW(h, 0, path, &len)) {
        std::wstring full(path, len);
        size_t sl = full.find_last_of(L"\\/");
        res = (sl != std::wstring::npos) ? full.substr(sl + 1) : full;
    }
    CloseHandle(h);
    return CleanProcDisplayName(res);
}

} // namespace

AudioEngine::~AudioEngine() {
    Shutdown();
}

void AudioEngine::BuildSoundsOnce() {
    if (soundsBuilt_) return;
    soundsBuilt_ = true;
    const uint32_t sr = 44100;
    constexpr float kTwoPi = 6.2831853f;

    // 1. Crystalline major-9th liquid glass boot chime (~1.15s)
    {
        const size_t n = static_cast<size_t>(sr * 1.15f);
        std::vector<float> buf(n, 0.0f);
        const float freqs[] = { 523.25f, 659.25f, 783.99f, 987.77f, 1174.66f }; // Cmaj9
        for (size_t i = 0; i < n; ++i) {
            float t = static_cast<float>(i) / sr;
            float env = std::min(1.0f, t / 0.015f) * std::exp(-t * 3.2f);
            float sum = 0.0f;
            for (int k = 0; k < 5; ++k) {
                float delay = k * 0.055f;
                if (t > delay) {
                    float lt = t - delay;
                    float le = std::min(1.0f, lt / 0.01f) * std::exp(-lt * 3.6f);
                    sum += std::sin(kTwoPi * freqs[k] * lt) * le * (0.22f - k * 0.02f);
                    sum += std::sin(kTwoPi * freqs[k] * 2.0f * lt) * le * 0.045f;
                }
            }
            buf[i] = sum * env * 0.75f;
        }
        wavChime_ = MakePcmWav(buf, sr);
    }

    // 2. Water droplet glass tap (~75ms)
    {
        const size_t n = static_cast<size_t>(sr * 0.075f);
        std::vector<float> buf(n, 0.0f);
        float phase = 0.0f;
        for (size_t i = 0; i < n; ++i) {
            float t = static_cast<float>(i) / sr;
            float freq = 880.0f + 720.0f * (t / 0.075f);
            phase += kTwoPi * freq / sr;
            float env = std::min(1.0f, t / 0.004f) * std::exp(-t * 48.0f);
            buf[i] = std::sin(phase) * env * 0.28f;
        }
        wavClick_ = MakePcmWav(buf, sr);
    }

    // 3. Soft glass whoosh (~160ms)
    {
        const size_t n = static_cast<size_t>(sr * 0.16f);
        std::vector<float> buf(n, 0.0f);
        uint32_t rng = 0x12345678u;
        float lp = 0.0f;
        for (size_t i = 0; i < n; ++i) {
            float t = static_cast<float>(i) / sr;
            rng = rng * 1664525u + 1013904223u;
            float noise = (static_cast<float>(rng >> 16) / 32768.0f) - 1.0f;
            float cutoff = 0.08f + 0.15f * std::sin(3.14159f * (t / 0.16f));
            lp += (noise - lp) * cutoff;
            float env = std::sin(3.14159f * (t / 0.16f));
            buf[i] = lp * env * 0.20f;
        }
        wavWhoosh_ = MakePcmWav(buf, sr);
    }
}

void AudioEngine::Init(bool enableLoopback) {
    BuildSoundsOnce();
    running_ = true;
    loopbackEnabled_ = enableLoopback;
    if (!loopbackThread_.joinable()) {
        loopbackThread_ = std::thread(&AudioEngine::LoopbackThreadProc, this);
    }
    if (!mediaThread_.joinable()) {
        mediaThread_ = std::thread(&AudioEngine::MediaThreadProc, this);
    }
}

void AudioEngine::Shutdown() {
    running_ = false;
    loopbackEnabled_ = false;
    if (loopbackThread_.joinable()) {
        loopbackThread_.join();
    }
    if (mediaThread_.joinable()) {
        mediaThread_.join();
    }
    PlaySoundW(nullptr, nullptr, 0);
}

void AudioEngine::SetLoopbackEnabled(bool enabled) {
    loopbackEnabled_ = enabled;
    if (!enabled) {
        bass_ = 0.0f;
        mid_ = 0.0f;
        high_ = 0.0f;
    }
}

AudioBands AudioEngine::GetBands() const {
    return { bass_.load(), mid_.load(), high_.load() };
}

void AudioEngine::PlayBootChime(bool enabled) {
    if (!enabled || wavChime_.empty()) return;
    PlaySoundW(reinterpret_cast<LPCWSTR>(wavChime_.data()), nullptr, SND_MEMORY | SND_ASYNC | SND_NODEFAULT);
}

void AudioEngine::PlayGlassClick(bool enabled) {
    if (!enabled || wavClick_.empty()) return;
    PlaySoundW(reinterpret_cast<LPCWSTR>(wavClick_.data()), nullptr, SND_MEMORY | SND_ASYNC | SND_NODEFAULT);
}

void AudioEngine::PlaySoftWhoosh(bool enabled) {
    if (!enabled || wavWhoosh_.empty()) return;
    PlaySoundW(reinterpret_cast<LPCWSTR>(wavWhoosh_.data()), nullptr, SND_MEMORY | SND_ASYNC | SND_NODEFAULT);
}

void AudioEngine::LoopbackThreadProc() {
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);

    while (running_) {
        if (!loopbackEnabled_) {
            Sleep(120);
            continue;
        }

        IMMDeviceEnumerator* enumerator = nullptr;
        IMMDevice* device = nullptr;
        IAudioClient* client = nullptr;
        IAudioCaptureClient* capture = nullptr;

        if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                    __uuidof(IMMDeviceEnumerator), reinterpret_cast<void**>(&enumerator))) || !enumerator) {
            Sleep(1000);
            continue;
        }

        if (SUCCEEDED(enumerator->GetDefaultAudioEndpoint(eRender, eConsole, &device)) && device &&
            SUCCEEDED(device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, reinterpret_cast<void**>(&client))) && client) {
            WAVEFORMATEX* wf = nullptr;
            if (SUCCEEDED(client->GetMixFormat(&wf)) && wf) {
                if (SUCCEEDED(client->Initialize(AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_LOOPBACK,
                                                 400000, 0, wf, nullptr)) &&
                    SUCCEEDED(client->GetService(__uuidof(IAudioCaptureClient), reinterpret_cast<void**>(&capture))) && capture) {
                    client->Start();

                    const bool isFloat = (wf->wFormatTag == WAVE_FORMAT_IEEE_FLOAT) ||
                                         (wf->wFormatTag == WAVE_FORMAT_EXTENSIBLE && wf->wBitsPerSample == 32);
                    const int ch = std::max<int>(1, wf->nChannels);
                    float lpBass = 0.0f, lpMid = 0.0f;
                    int silentStreak = 0;

                    while (running_ && loopbackEnabled_) {
                        Sleep(silentStreak >= 8 ? 250 : 45);
                        UINT32 pktSize = 0;
                        if (FAILED(capture->GetNextPacketSize(&pktSize))) break;
                        float accBass = 0.0f, accMid = 0.0f, accHigh = 0.0f;
                        UINT32 totalFrames = 0;

                        while (pktSize > 0) {
                            BYTE* data = nullptr;
                            UINT32 frames = 0;
                            DWORD flags = 0;
                            if (FAILED(capture->GetBuffer(&data, &frames, &flags, nullptr, nullptr))) break;

                            if (!(flags & AUDCLNT_BUFFERFLAGS_SILENT) && data && isFloat) {
                                const float* fdata = reinterpret_cast<const float*>(data);
                                for (UINT32 i = 0; i < frames; ++i) {
                                    float s = fdata[i * ch];
                                    lpBass += (s - lpBass) * 0.03f;
                                    lpMid += (s - lpMid) * 0.18f;
                                    float b = lpBass;
                                    float m = lpMid - lpBass;
                                    float h = s - lpMid;
                                    accBass += b * b;
                                    accMid += m * m;
                                    accHigh += h * h;
                                }
                                totalFrames += frames;
                            }
                            capture->ReleaseBuffer(frames);
                            if (FAILED(capture->GetNextPacketSize(&pktSize))) break;
                        }

                        if (totalFrames > 0) {
                            silentStreak = 0;
                            float rb = std::clamp(std::sqrt(accBass / totalFrames) * 5.2f, 0.0f, 1.0f);
                            float rm = std::clamp(std::sqrt(accMid / totalFrames) * 6.0f, 0.0f, 1.0f);
                            float rh = std::clamp(std::sqrt(accHigh / totalFrames) * 6.5f, 0.0f, 1.0f);
                            bass_ = bass_.load() * 0.65f + rb * 0.35f;
                            mid_ = mid_.load() * 0.65f + rm * 0.35f;
                            high_ = high_.load() * 0.65f + rh * 0.35f;
                        } else {
                            if (silentStreak < 20) ++silentStreak;
                            bass_ = bass_.load() * 0.70f;
                            mid_ = mid_.load() * 0.70f;
                            high_ = high_.load() * 0.70f;
                        }
                    }
                    client->Stop();
                }
                CoTaskMemFree(wf);
            }
        }

        if (capture) capture->Release();
        if (client) client->Release();
        if (device) device->Release();
        if (enumerator) enumerator->Release();
        if (running_) Sleep(500);
    }

    CoUninitialize();
}

float AudioEngine::GetMasterVolume() const {
    float vol = 0.5f;
    IMMDeviceEnumerator* en = nullptr;
    IMMDevice* dev = nullptr;
    IAudioEndpointVolume* ep = nullptr;
    if (SUCCEEDED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                   __uuidof(IMMDeviceEnumerator), reinterpret_cast<void**>(&en))) && en) {
        if (SUCCEEDED(en->GetDefaultAudioEndpoint(eRender, eConsole, &dev)) && dev) {
            if (SUCCEEDED(dev->Activate(__uuidof(IAudioEndpointVolume), CLSCTX_ALL, nullptr, reinterpret_cast<void**>(&ep))) && ep) {
                ep->GetMasterVolumeLevelScalar(&vol);
                ep->Release();
            }
            dev->Release();
        }
        en->Release();
    }
    return vol;
}

void AudioEngine::SetMasterVolume(float v) {
    v = std::clamp(v, 0.0f, 1.0f);
    IMMDeviceEnumerator* en = nullptr;
    IMMDevice* dev = nullptr;
    IAudioEndpointVolume* ep = nullptr;
    if (SUCCEEDED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                   __uuidof(IMMDeviceEnumerator), reinterpret_cast<void**>(&en))) && en) {
        if (SUCCEEDED(en->GetDefaultAudioEndpoint(eRender, eConsole, &dev)) && dev) {
            if (SUCCEEDED(dev->Activate(__uuidof(IAudioEndpointVolume), CLSCTX_ALL, nullptr, reinterpret_cast<void**>(&ep))) && ep) {
                ep->SetMasterVolumeLevelScalar(v, nullptr);
                ep->Release();
            }
            dev->Release();
        }
        en->Release();
    }
}

bool AudioEngine::IsMasterMuted() const {
    BOOL muted = FALSE;
    IMMDeviceEnumerator* en = nullptr;
    IMMDevice* dev = nullptr;
    IAudioEndpointVolume* ep = nullptr;
    if (SUCCEEDED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                   __uuidof(IMMDeviceEnumerator), reinterpret_cast<void**>(&en))) && en) {
        if (SUCCEEDED(en->GetDefaultAudioEndpoint(eRender, eConsole, &dev)) && dev) {
            if (SUCCEEDED(dev->Activate(__uuidof(IAudioEndpointVolume), CLSCTX_ALL, nullptr, reinterpret_cast<void**>(&ep))) && ep) {
                ep->GetMute(&muted);
                ep->Release();
            }
            dev->Release();
        }
        en->Release();
    }
    return muted != FALSE;
}

void AudioEngine::SetMasterMuted(bool m) {
    IMMDeviceEnumerator* en = nullptr;
    IMMDevice* dev = nullptr;
    IAudioEndpointVolume* ep = nullptr;
    if (SUCCEEDED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                   __uuidof(IMMDeviceEnumerator), reinterpret_cast<void**>(&en))) && en) {
        if (SUCCEEDED(en->GetDefaultAudioEndpoint(eRender, eConsole, &dev)) && dev) {
            if (SUCCEEDED(dev->Activate(__uuidof(IAudioEndpointVolume), CLSCTX_ALL, nullptr, reinterpret_cast<void**>(&ep))) && ep) {
                ep->SetMute(m ? TRUE : FALSE, nullptr);
                ep->Release();
            }
            dev->Release();
        }
        en->Release();
    }
}

std::vector<AppAudioSessionInfo> AudioEngine::EnumerateAppSessions() const {
    std::vector<AppAudioSessionInfo> result;
    IMMDeviceEnumerator* en = nullptr;
    IMMDevice* dev = nullptr;
    IAudioSessionManager2* mgr = nullptr;
    IAudioSessionEnumerator* sessEnum = nullptr;

    if (SUCCEEDED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                   __uuidof(IMMDeviceEnumerator), reinterpret_cast<void**>(&en))) && en) {
        if (SUCCEEDED(en->GetDefaultAudioEndpoint(eRender, eConsole, &dev)) && dev &&
            SUCCEEDED(dev->Activate(__uuidof(IAudioSessionManager2), CLSCTX_ALL, nullptr, reinterpret_cast<void**>(&mgr))) && mgr &&
            SUCCEEDED(mgr->GetSessionEnumerator(&sessEnum)) && sessEnum) {
            int count = 0;
            sessEnum->GetCount(&count);
            for (int i = 0; i < count; ++i) {
                IAudioSessionControl* ctrl = nullptr;
                if (SUCCEEDED(sessEnum->GetSession(i, &ctrl)) && ctrl) {
                    AudioSessionState st{};
                    ctrl->GetState(&st);
                    IAudioSessionControl2* ctrl2 = nullptr;
                    ISimpleAudioVolume* sav = nullptr;
                    if (st != AudioSessionStateExpired &&
                        SUCCEEDED(ctrl->QueryInterface(__uuidof(IAudioSessionControl2), reinterpret_cast<void**>(&ctrl2))) &&
                        SUCCEEDED(ctrl->QueryInterface(__uuidof(ISimpleAudioVolume), reinterpret_cast<void**>(&sav)))) {
                        DWORD pid = 0;
                        ctrl2->GetProcessId(&pid);
                        if (pid != 0 && pid != GetCurrentProcessId()) {
                            AppAudioSessionInfo info;
                            info.pid = pid;
                            info.name = GetProcessNameByPid(pid);
                            if (info.name.empty()) {
                                LPWSTR disp = nullptr;
                                if (SUCCEEDED(ctrl->GetDisplayName(&disp)) && disp) {
                                    info.name = disp;
                                    CoTaskMemFree(disp);
                                }
                            }
                            if (!info.name.empty()) {
                                sav->GetMasterVolume(&info.volume);
                                BOOL m = FALSE;
                                sav->GetMute(&m);
                                info.muted = (m != FALSE);
                                bool dup = false;
                                for (const auto& ex : result) {
                                    if (ex.pid == info.pid) { dup = true; break; }
                                }
                                if (!dup) result.push_back(std::move(info));
                            }
                        }
                    }
                    if (sav) sav->Release();
                    if (ctrl2) ctrl2->Release();
                    ctrl->Release();
                }
            }
        }
    }
    if (sessEnum) sessEnum->Release();
    if (mgr) mgr->Release();
    if (dev) dev->Release();
    if (en) en->Release();
    return result;
}

bool AudioEngine::SetAppSessionVolume(unsigned long pid, float v) {
    v = std::clamp(v, 0.0f, 1.0f);
    bool updated = false;
    IMMDeviceEnumerator* en = nullptr;
    IMMDevice* dev = nullptr;
    IAudioSessionManager2* mgr = nullptr;
    IAudioSessionEnumerator* sessEnum = nullptr;
    if (SUCCEEDED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                   __uuidof(IMMDeviceEnumerator), reinterpret_cast<void**>(&en))) && en &&
        SUCCEEDED(en->GetDefaultAudioEndpoint(eRender, eConsole, &dev)) && dev &&
        SUCCEEDED(dev->Activate(__uuidof(IAudioSessionManager2), CLSCTX_ALL, nullptr, reinterpret_cast<void**>(&mgr))) && mgr &&
        SUCCEEDED(mgr->GetSessionEnumerator(&sessEnum)) && sessEnum) {
        int count = 0;
        sessEnum->GetCount(&count);
        for (int i = 0; i < count; ++i) {
            IAudioSessionControl* ctrl = nullptr;
            if (SUCCEEDED(sessEnum->GetSession(i, &ctrl)) && ctrl) {
                IAudioSessionControl2* ctrl2 = nullptr;
                ISimpleAudioVolume* sav = nullptr;
                if (SUCCEEDED(ctrl->QueryInterface(__uuidof(IAudioSessionControl2), reinterpret_cast<void**>(&ctrl2))) &&
                    SUCCEEDED(ctrl->QueryInterface(__uuidof(ISimpleAudioVolume), reinterpret_cast<void**>(&sav)))) {
                    DWORD p = 0;
                    ctrl2->GetProcessId(&p);
                    if (p == pid) {
                        sav->SetMasterVolume(v, nullptr);
                        updated = true;
                    }
                }
                if (sav) sav->Release();
                if (ctrl2) ctrl2->Release();
                ctrl->Release();
            }
        }
    }
    if (sessEnum) sessEnum->Release();
    if (mgr) mgr->Release();
    if (dev) dev->Release();
    if (en) en->Release();
    return updated;
}

bool AudioEngine::SetAppSessionMuted(unsigned long pid, bool muted) {
    bool updated = false;
    IMMDeviceEnumerator* en = nullptr;
    IMMDevice* dev = nullptr;
    IAudioSessionManager2* mgr = nullptr;
    IAudioSessionEnumerator* sessEnum = nullptr;
    if (SUCCEEDED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                   __uuidof(IMMDeviceEnumerator), reinterpret_cast<void**>(&en))) && en &&
        SUCCEEDED(en->GetDefaultAudioEndpoint(eRender, eConsole, &dev)) && dev &&
        SUCCEEDED(dev->Activate(__uuidof(IAudioSessionManager2), CLSCTX_ALL, nullptr, reinterpret_cast<void**>(&mgr))) && mgr &&
        SUCCEEDED(mgr->GetSessionEnumerator(&sessEnum)) && sessEnum) {
        int count = 0;
        sessEnum->GetCount(&count);
        for (int i = 0; i < count; ++i) {
            IAudioSessionControl* ctrl = nullptr;
            if (SUCCEEDED(sessEnum->GetSession(i, &ctrl)) && ctrl) {
                IAudioSessionControl2* ctrl2 = nullptr;
                ISimpleAudioVolume* sav = nullptr;
                if (SUCCEEDED(ctrl->QueryInterface(__uuidof(IAudioSessionControl2), reinterpret_cast<void**>(&ctrl2))) &&
                    SUCCEEDED(ctrl->QueryInterface(__uuidof(ISimpleAudioVolume), reinterpret_cast<void**>(&sav)))) {
                    DWORD p = 0;
                    ctrl2->GetProcessId(&p);
                    if (p == pid) {
                        sav->SetMute(muted ? TRUE : FALSE, nullptr);
                        updated = true;
                    }
                }
                if (sav) sav->Release();
                if (ctrl2) ctrl2->Release();
                ctrl->Release();
            }
        }
    }
    if (sessEnum) sessEnum->Release();
    if (mgr) mgr->Release();
    if (dev) dev->Release();
    if (en) en->Release();
    return updated;
}

NowPlayingInfo AudioEngine::GetNowPlaying() const {
    std::lock_guard<std::mutex> lk(mediaMtx_);
    return nowPlaying_;
}

void AudioEngine::MediaThreadProc() {
    winrt::init_apartment(winrt::apartment_type::multi_threaded);
    using namespace winrt::Windows::Media::Control;

    GlobalSystemMediaTransportControlsSessionManager mgr{ nullptr };
    while (running_) {
        try {
            if (!mgr) mgr = GlobalSystemMediaTransportControlsSessionManager::RequestAsync().get();
            auto session = mgr ? mgr.GetCurrentSession() : nullptr;
            if (!session) {
                std::lock_guard<std::mutex> lk(mediaMtx_);
                nowPlaying_ = NowPlayingInfo{};
            } else {
                auto pb = session.GetPlaybackInfo();
                auto props = session.TryGetMediaPropertiesAsync().get();
                NowPlayingInfo info;
                info.valid = true;
                info.isPlaying = (pb.PlaybackStatus() == GlobalSystemMediaTransportControlsSessionPlaybackStatus::Playing);
                info.title = std::wstring(props.Title());
                info.artist = std::wstring(props.Artist());
                if (info.title.empty()) info.valid = false;
                std::lock_guard<std::mutex> lk(mediaMtx_);
                nowPlaying_ = std::move(info);
            }
        } catch (...) {
            mgr = nullptr;
        }
        for (int i = 0; i < 25 && running_; ++i) Sleep(100);
    }
    mgr = nullptr;
    winrt::uninit_apartment();
}

void AudioEngine::MediaPlayPause() {
    std::thread([]() {
        winrt::init_apartment(winrt::apartment_type::multi_threaded);
        try {
            auto mgr = winrt::Windows::Media::Control::GlobalSystemMediaTransportControlsSessionManager::RequestAsync().get();
            if (auto s = mgr.GetCurrentSession()) {
                s.TryTogglePlayPauseAsync().get();
                winrt::uninit_apartment();
                return;
            }
        } catch (...) {}
        winrt::uninit_apartment();
        keybd_event(VK_MEDIA_PLAY_PAUSE, 0, 0, 0);
        keybd_event(VK_MEDIA_PLAY_PAUSE, 0, KEYEVENTF_KEYUP, 0);
    }).detach();
}

void AudioEngine::MediaNext() {
    std::thread([]() {
        winrt::init_apartment(winrt::apartment_type::multi_threaded);
        try {
            auto mgr = winrt::Windows::Media::Control::GlobalSystemMediaTransportControlsSessionManager::RequestAsync().get();
            if (auto s = mgr.GetCurrentSession()) {
                s.TrySkipNextAsync().get();
                winrt::uninit_apartment();
                return;
            }
        } catch (...) {}
        winrt::uninit_apartment();
        keybd_event(VK_MEDIA_NEXT_TRACK, 0, 0, 0);
        keybd_event(VK_MEDIA_NEXT_TRACK, 0, KEYEVENTF_KEYUP, 0);
    }).detach();
}

void AudioEngine::MediaPrev() {
    std::thread([]() {
        winrt::init_apartment(winrt::apartment_type::multi_threaded);
        try {
            auto mgr = winrt::Windows::Media::Control::GlobalSystemMediaTransportControlsSessionManager::RequestAsync().get();
            if (auto s = mgr.GetCurrentSession()) {
                s.TrySkipPreviousAsync().get();
                winrt::uninit_apartment();
                return;
            }
        } catch (...) {}
        winrt::uninit_apartment();
        keybd_event(VK_MEDIA_PREV_TRACK, 0, 0, 0);
        keybd_event(VK_MEDIA_PREV_TRACK, 0, KEYEVENTF_KEYUP, 0);
    }).detach();
}

} // namespace lequ
