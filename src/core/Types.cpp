#include "Types.hpp"
#include <windows.h>
#include <shlobj.h>
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace fs = std::filesystem;

namespace lequ {

std::wstring Utf8ToWide(const std::string& utf8) {
    if (utf8.empty()) return {};
    int len = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
    if (len <= 0) return {};
    std::wstring out(static_cast<size_t>(len), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), out.data(), len);
    return out;
}

std::string WideToUtf8(const std::wstring& wide) {
    if (wide.empty()) return {};
    int len = WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), nullptr, 0, nullptr, nullptr);
    if (len <= 0) return {};
    std::string out(static_cast<size_t>(len), '\0');
    WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), out.data(), len, nullptr, nullptr);
    return out;
}

std::wstring GetLequDataDir() {
    wchar_t* path = nullptr;
    std::wstring dir;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, KF_FLAG_CREATE, nullptr, &path)) && path) {
        dir = std::wstring(path) + L"\\LequOS";
        CoTaskMemFree(path);
    } else {
        dir = L".\\LequOSData";
    }
    EnsureDirectoryExists(dir);
    return dir;
}

std::wstring GetLequProgramDataDir() {
    wchar_t* path = nullptr;
    std::wstring dir;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_ProgramData, 0, nullptr, &path)) && path) {
        dir = std::wstring(path) + L"\\LequOS";
        CoTaskMemFree(path);
    } else {
        dir = GetLequDataDir();
    }
    return dir;
}

std::wstring GetExePath() {
    std::wstring buf(MAX_PATH, L'\0');
    DWORD len = GetModuleFileNameW(nullptr, buf.data(), static_cast<DWORD>(buf.size()));
    while (len >= buf.size() - 1) {
        buf.resize(buf.size() * 2);
        len = GetModuleFileNameW(nullptr, buf.data(), static_cast<DWORD>(buf.size()));
    }
    buf.resize(len);
    return buf;
}

bool EnsureDirectoryExists(const std::wstring& dirPath) {
    std::error_code ec;
    if (fs::exists(dirPath, ec)) return fs::is_directory(dirPath, ec);
    return fs::create_directories(dirPath, ec);
}

std::vector<ThemePreset> GetBuiltinPresets() {
    return {
        ThemePreset{
            L"tahoe_crystal", L"macOS Tahoe Crystal", false,
            { 0.36f, 0.76f, 0.98f, 1.0f },
            { 0.62f, 0.54f, 0.98f, 1.0f },
            { 0.92f, 0.98f, 1.00f, 1.0f },
            { 0.14f, 0.24f, 0.42f, 1.0f },
            { 0.96f, 0.98f, 1.00f, 0.22f },
            { 0.42f, 0.82f, 1.00f, 1.0f },
            0.60f, 0.92f, 0.68f, 0.86f
        },
        ThemePreset{
            L"aurora_prism", L"Aurora Liquid Prism", true,
            { 0.10f, 0.84f, 0.88f, 1.0f },
            { 0.52f, 0.34f, 0.98f, 1.0f },
            { 0.78f, 0.96f, 1.00f, 1.0f },
            { 0.04f, 0.07f, 0.16f, 1.0f },
            { 0.12f, 0.16f, 0.24f, 0.42f },
            { 0.24f, 0.90f, 0.94f, 1.0f },
            0.78f, 1.00f, 0.90f, 0.88f
        },
        ThemePreset{
            L"midnight_obsidian", L"Midnight Obsidian Glass", true,
            { 0.18f, 0.34f, 0.58f, 1.0f },
            { 0.32f, 0.26f, 0.48f, 1.0f },
            { 0.74f, 0.84f, 0.98f, 1.0f },
            { 0.02f, 0.03f, 0.06f, 1.0f },
            { 0.08f, 0.10f, 0.15f, 0.52f },
            { 0.56f, 0.74f, 0.98f, 1.0f },
            0.48f, 0.82f, 0.45f, 0.92f
        },
        ThemePreset{
            L"rose_quartz", L"Rose Quartz Frost", false,
            { 0.98f, 0.56f, 0.72f, 1.0f },
            { 0.72f, 0.54f, 0.96f, 1.0f },
            { 1.00f, 0.93f, 0.96f, 1.0f },
            { 0.22f, 0.11f, 0.24f, 1.0f },
            { 1.00f, 0.95f, 0.97f, 0.24f },
            { 0.98f, 0.64f, 0.80f, 1.0f },
            0.55f, 0.88f, 0.62f, 0.85f
        },
        ThemePreset{
            L"emerald_mint", L"Emerald Mint Glass", true,
            { 0.14f, 0.86f, 0.66f, 1.0f },
            { 0.16f, 0.58f, 0.88f, 1.0f },
            { 0.82f, 1.00f, 0.94f, 1.0f },
            { 0.03f, 0.10f, 0.10f, 1.0f },
            { 0.10f, 0.18f, 0.18f, 0.44f },
            { 0.24f, 0.92f, 0.72f, 1.0f },
            0.62f, 0.92f, 0.65f, 0.86f
        }
    };
}

ThemePreset ResolveActiveTheme(const AppConfig& cfg, int currentHour24) {
    auto presets = GetBuiltinPresets();
    ThemePreset base = presets[0];

    if (cfg.useCustomTheme) {
        base = cfg.customTheme;
    } else {
        for (const auto& p : presets) {
            if (p.id == cfg.activeThemeId) {
                base = p;
                break;
            }
        }
    }

    if (cfg.autoDayNight) {
        int hour = currentHour24;
        if (hour < 0) {
            SYSTEMTIME st{};
            GetLocalTime(&st);
            hour = st.wHour;
        }
        const bool isNight = (hour >= 19 || hour < 6);
        if (isNight && !base.darkMode) {
            // Smoothly shift toward Midnight Obsidian Glass at night
            const ThemePreset& night = presets[2];
            base.darkMode = true;
            base.colorA = LerpColor(base.colorA, night.colorA, 0.72f);
            base.colorB = LerpColor(base.colorB, night.colorB, 0.72f);
            base.bgBase = night.bgBase;
            base.glassTint = night.glassTint;
        } else if (!isNight && base.darkMode && cfg.activeThemeId == L"midnight_obsidian") {
            base = presets[0];
        }
    }
    return base;
}

void PopulateDefaultConfig(AppConfig& cfg) {
    cfg = AppConfig{};
    cfg.customTheme = GetBuiltinPresets()[0];
    cfg.customTheme.id = L"custom";
    cfg.customTheme.name = L"Custom Liquid Glass";

    cfg.dockPins = {
        { L"Finder", L"explorer.exe", L"", false },
        { L"Safari", L"msedge.exe", L"", false },
        { L"Terminal", L"wt.exe", L"", false },
        { L"Settings", L"ms-settings:", L"", false }
    };

    // Safe exclusions by default so games/video/creative apps never lose FPS or color fidelity
    cfg.appRules = {
        { L"obs64.exe", GlassRuleMode::ExcludeNative },
        { L"photoshop.exe", GlassRuleMode::ExcludeNative },
        { L"premiere.exe", GlassRuleMode::ExcludeNative },
        { L"valorant-win64-shipping.exe", GlassRuleMode::ExcludeNative },
        { L"cs2.exe", GlassRuleMode::ExcludeNative },
        { L"code.exe", GlassRuleMode::FullLiquidGlass },
        { L"windowsterminal.exe", GlassRuleMode::FullLiquidGlass },
        { L"explorer.exe", GlassRuleMode::FullLiquidGlass }
    };
}

// --- Lightweight Zero-Dependency JSON Writer & Parser ---
namespace {

std::string JsonEscape(const std::string& s) {
    std::string out;
    out.reserve(s.size() + 8);
    out.push_back('"');
    for (unsigned char c : s) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20) {
                    char buf[8];
                    std::snprintf(buf, sizeof(buf), "\\u%04x", c);
                    out += buf;
                } else {
                    out.push_back(static_cast<char>(c));
                }
        }
    }
    out.push_back('"');
    return out;
}

std::string ColorJson(const ColorF& c) {
    char buf[128];
    std::snprintf(buf, sizeof(buf), "[%.4f, %.4f, %.4f, %.4f]", c.r, c.g, c.b, c.a);
    return buf;
}

void WriteThemeBody(std::ostringstream& os, const ThemePreset& t, const char* indent) {
    os << indent << "\"id\": " << JsonEscape(WideToUtf8(t.id)) << ",\n"
       << indent << "\"name\": " << JsonEscape(WideToUtf8(t.name)) << ",\n"
       << indent << "\"darkMode\": " << (t.darkMode ? "true" : "false") << ",\n"
       << indent << "\"colorA\": " << ColorJson(t.colorA) << ",\n"
       << indent << "\"colorB\": " << ColorJson(t.colorB) << ",\n"
       << indent << "\"colorC\": " << ColorJson(t.colorC) << ",\n"
       << indent << "\"bgBase\": " << ColorJson(t.bgBase) << ",\n"
       << indent << "\"glassTint\": " << ColorJson(t.glassTint) << ",\n"
       << indent << "\"accentGlow\": " << ColorJson(t.accentGlow) << ",\n"
       << indent << "\"waveSpeed\": " << t.waveSpeed << ",\n"
       << indent << "\"refraction\": " << t.refraction << ",\n"
       << indent << "\"chromaticEdge\": " << t.chromaticEdge << ",\n"
       << indent << "\"blurStrength\": " << t.blurStrength << "\n";
}

struct JsonVal {
    enum Type { Null, Bool, Num, Str, Arr, Obj };
    Type type = Null;
    bool b = false;
    double n = 0.0;
    std::string s;
    std::vector<JsonVal> arr;
    std::vector<std::pair<std::string, JsonVal>> obj;

    const JsonVal* Get(const char* key) const {
        if (type != Obj) return nullptr;
        for (const auto& kv : obj) {
            if (kv.first == key) return &kv.second;
        }
        return nullptr;
    }
    std::wstring WStr(const char* key, const std::wstring& def = L"") const {
        const JsonVal* v = Get(key);
        return (v && v->type == Str) ? Utf8ToWide(v->s) : def;
    }
    bool BoolVal(const char* key, bool def) const {
        const JsonVal* v = Get(key);
        return (v && v->type == Bool) ? v->b : def;
    }
    int IntVal(const char* key, int def) const {
        const JsonVal* v = Get(key);
        return (v && v->type == Num) ? static_cast<int>(v->n) : def;
    }
    float FloatVal(const char* key, float def) const {
        const JsonVal* v = Get(key);
        return (v && v->type == Num) ? static_cast<float>(v->n) : def;
    }
    ColorF ColorVal(const char* key, ColorF def) const {
        const JsonVal* v = Get(key);
        if (!v || v->type != Arr || v->arr.size() < 4) return def;
        return {
            static_cast<float>(v->arr[0].n),
            static_cast<float>(v->arr[1].n),
            static_cast<float>(v->arr[2].n),
            static_cast<float>(v->arr[3].n)
        };
    }
};

class JsonParser {
    const std::string& src_;
    size_t pos_ = 0;

    void SkipWs() {
        while (pos_ < src_.size() && (src_[pos_] == ' ' || src_[pos_] == '\t' || src_[pos_] == '\n' || src_[pos_] == '\r')) {
            ++pos_;
        }
    }
    bool Match(char c) {
        SkipWs();
        if (pos_ < src_.size() && src_[pos_] == c) { ++pos_; return true; }
        return false;
    }
    bool ParseString(std::string& out) {
        SkipWs();
        if (pos_ >= src_.size() || src_[pos_] != '"') return false;
        ++pos_;
        out.clear();
        while (pos_ < src_.size()) {
            char c = src_[pos_++];
            if (c == '"') return true;
            if (c == '\\') {
                if (pos_ >= src_.size()) return false;
                char esc = src_[pos_++];
                switch (esc) {
                    case '"': out.push_back('"'); break;
                    case '\\': out.push_back('\\'); break;
                    case '/': out.push_back('/'); break;
                    case 'b': out.push_back('\b'); break;
                    case 'f': out.push_back('\f'); break;
                    case 'n': out.push_back('\n'); break;
                    case 'r': out.push_back('\r'); break;
                    case 't': out.push_back('\t'); break;
                    case 'u': {
                        if (pos_ + 4 > src_.size()) return false;
                        unsigned int cp = 0;
                        for (int i = 0; i < 4; ++i) {
                            char h = src_[pos_++];
                            cp <<= 4;
                            if (h >= '0' && h <= '9') cp |= (h - '0');
                            else if (h >= 'a' && h <= 'f') cp |= (h - 'a' + 10);
                            else if (h >= 'A' && h <= 'F') cp |= (h - 'A' + 10);
                            else return false;
                        }
                        if (cp < 0x80) out.push_back(static_cast<char>(cp));
                        else if (cp < 0x800) {
                            out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
                            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
                        } else {
                            out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
                            out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
                            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
                        }
                        break;
                    }
                    default: out.push_back(esc); break;
                }
            } else {
                out.push_back(c);
            }
        }
        return false;
    }

public:
    explicit JsonParser(const std::string& src) : src_(src) {}

    bool Parse(JsonVal& out) {
        SkipWs();
        if (pos_ >= src_.size()) return false;
        char c = src_[pos_];
        if (c == '{') {
            out = JsonVal{};
            out.type = JsonVal::Obj;
            ++pos_;
            if (Match('}')) return true;
            while (true) {
                std::string key;
                if (!ParseString(key)) return false;
                if (!Match(':')) return false;
                JsonVal val;
                if (!Parse(val)) return false;
                out.obj.emplace_back(std::move(key), std::move(val));
                if (Match('}')) return true;
                if (!Match(',')) return false;
            }
        }
        if (c == '[') {
            out = JsonVal{};
            out.type = JsonVal::Arr;
            ++pos_;
            if (Match(']')) return true;
            while (true) {
                JsonVal val;
                if (!Parse(val)) return false;
                out.arr.push_back(std::move(val));
                if (Match(']')) return true;
                if (!Match(',')) return false;
            }
        }
        if (c == '"') {
            out = JsonVal{};
            out.type = JsonVal::Str;
            return ParseString(out.s);
        }
        if (src_.compare(pos_, 4, "true") == 0) {
            pos_ += 4;
            out = JsonVal{}; out.type = JsonVal::Bool; out.b = true;
            if (loadedVer < 3) {
        outCfg.liveWallpaper = false;
        outCfg.syncNativeWallpaper = true;
    }
    return true;
        }
        if (src_.compare(pos_, 5, "false") == 0) {
            pos_ += 5;
            out = JsonVal{}; out.type = JsonVal::Bool; out.b = false;
            if (loadedVer < 3) {
        outCfg.liveWallpaper = false;
        outCfg.syncNativeWallpaper = true;
    }
    return true;
        }
        if (src_.compare(pos_, 4, "null") == 0) {
            pos_ += 4;
            out = JsonVal{}; out.type = JsonVal::Null;
            if (loadedVer < 3) {
        outCfg.liveWallpaper = false;
        outCfg.syncNativeWallpaper = true;
    }
    return true;
        }
        if (c == '-' || std::isdigit(static_cast<unsigned char>(c))) {
            size_t start = pos_;
            if (src_[pos_] == '-') ++pos_;
            while (pos_ < src_.size() && (std::isdigit(static_cast<unsigned char>(src_[pos_])) ||
                   src_[pos_] == '.' || src_[pos_] == 'e' || src_[pos_] == 'E' ||
                   src_[pos_] == '+' || src_[pos_] == '-')) {
                if ((src_[pos_] == '+' || src_[pos_] == '-') && src_[pos_ - 1] != 'e' && src_[pos_ - 1] != 'E') break;
                ++pos_;
            }
            out = JsonVal{};
            out.type = JsonVal::Num;
            out.n = std::strtod(src_.substr(start, pos_ - start).c_str(), nullptr);
            if (loadedVer < 3) {
        outCfg.liveWallpaper = false;
        outCfg.syncNativeWallpaper = true;
    }
    return true;
        }
        return false;
    }
};

void ReadThemeFromObj(const JsonVal& o, ThemePreset& t) {
    t.id = o.WStr("id", t.id);
    t.name = o.WStr("name", t.name);
    t.darkMode = o.BoolVal("darkMode", t.darkMode);
    t.colorA = o.ColorVal("colorA", t.colorA);
    t.colorB = o.ColorVal("colorB", t.colorB);
    t.colorC = o.ColorVal("colorC", t.colorC);
    t.bgBase = o.ColorVal("bgBase", t.bgBase);
    t.glassTint = o.ColorVal("glassTint", t.glassTint);
    t.accentGlow = o.ColorVal("accentGlow", t.accentGlow);
    t.waveSpeed = o.FloatVal("waveSpeed", t.waveSpeed);
    t.refraction = o.FloatVal("refraction", t.refraction);
    t.chromaticEdge = o.FloatVal("chromaticEdge", t.chromaticEdge);
    t.blurStrength = o.FloatVal("blurStrength", t.blurStrength);
}

} // namespace

std::string SerializeThemePresetJson(const ThemePreset& preset) {
    std::ostringstream os;
    os << "{\n";
    WriteThemeBody(os, preset, "  ");
    os << "}\n";
    return os.str();
}

bool DeserializeThemePresetJson(const std::string& json, ThemePreset& outPreset) {
    JsonParser p(json);
    JsonVal root;
    if (!p.Parse(root) || root.type != JsonVal::Obj) return false;
    ReadThemeFromObj(root, outPreset);
    if (loadedVer < 3) {
        outCfg.liveWallpaper = false;
        outCfg.syncNativeWallpaper = true;
    }
    return true;
}

std::string SerializeConfigJson(const AppConfig& cfg) {
    std::ostringstream os;
    os << "{\n";
    os << "  \"configVersion\": " << cfg.configVersion << ",\n";
    os << "  \"activeThemeId\": " << JsonEscape(WideToUtf8(cfg.activeThemeId)) << ",\n";
    os << "  \"useCustomTheme\": " << (cfg.useCustomTheme ? "true" : "false") << ",\n";
    os << "  \"customTheme\": {\n";
    WriteThemeBody(os, cfg.customTheme, "    ");
    os << "  },\n";
    os << "  \"preferredTier\": " << static_cast<int>(cfg.preferredTier) << ",\n";
    os << "  \"liveWallpaper\": " << (cfg.liveWallpaper ? "true" : "false") << ",\n";
    os << "  \"autoDayNight\": " << (cfg.autoDayNight ? "true" : "false") << ",\n";
    os << "  \"musicReactive\": " << (cfg.musicReactive ? "true" : "false") << ",\n";
    os << "  \"clickRipples\": " << (cfg.clickRipples ? "true" : "false") << ",\n";
    os << "  \"glassCursors\": " << (cfg.glassCursors ? "true" : "false") << ",\n";
    os << "  \"glassSounds\": " << (cfg.glassSounds ? "true" : "false") << ",\n";
    os << "  \"windowGlassifier\": " << (cfg.windowGlassifier ? "true" : "false") << ",\n";
    os << "  \"hideNativeTaskbar\": " << (cfg.hideNativeTaskbar ? "true" : "false") << ",\n";
    os << "  \"hideDesktopIconsOnIdle\": " << (cfg.hideDesktopIconsOnIdle ? "true" : "false") << ",\n";
    os << "  \"autoPauseFullscreen\": " << (cfg.autoPauseFullscreen ? "true" : "false") << ",\n";
    os << "  \"focusDimming\": " << (cfg.focusDimming ? "true" : "false") << ",\n";
    os << "  \"gamingFocusMode\": " << (cfg.gamingFocusMode ? "true" : "false") << ",\n";
    os << "  \"dockAutoHide\": " << (cfg.dockAutoHide ? "true" : "false") << ",\n";
    os << "  \"dockScale\": " << cfg.dockScale << ",\n";
    os << "  \"dockMagnification\": " << cfg.dockMagnification << ",\n";
    os << "  \"autoStartTask\": " << (cfg.autoStartTask ? "true" : "false") << ",\n";
    os << "  \"zeroFlashShellBoot\": " << (cfg.zeroFlashShellBoot ? "true" : "false") << ",\n";
    os << "  \"syncNativeWallpaper\": " << (cfg.syncNativeWallpaper ? "true" : "false") << ",\n";
    os << "  \"restartBootSpeed\": " << static_cast<int>(cfg.restartBootSpeed) << ",\n";
    os << "  \"cornerTopLeft\": " << static_cast<int>(cfg.cornerTopLeft) << ",\n";
    os << "  \"cornerTopRight\": " << static_cast<int>(cfg.cornerTopRight) << ",\n";
    os << "  \"cornerBottomLeft\": " << static_cast<int>(cfg.cornerBottomLeft) << ",\n";
    os << "  \"cornerBottomRight\": " << static_cast<int>(cfg.cornerBottomRight) << ",\n";

    os << "  \"widgets\": {\n"
       << "    \"enabled\": " << (cfg.widgets.enabled ? "true" : "false") << ",\n"
       << "    \"showClock\": " << (cfg.widgets.showClock ? "true" : "false") << ",\n"
       << "    \"showTelemetry\": " << (cfg.widgets.showTelemetry ? "true" : "false") << ",\n"
       << "    \"showNowPlaying\": " << (cfg.widgets.showNowPlaying ? "true" : "false") << ",\n"
       << "    \"showStickyNote\": " << (cfg.widgets.showStickyNote ? "true" : "false") << ",\n"
       << "    \"showWeather\": " << (cfg.widgets.showWeather ? "true" : "false") << ",\n"
       << "    \"weatherCity\": " << JsonEscape(WideToUtf8(cfg.widgets.weatherCity)) << ",\n"
       << "    \"stickyNoteText\": " << JsonEscape(WideToUtf8(cfg.widgets.stickyNoteText)) << ",\n"
       << "    \"clockX\": " << cfg.widgets.clockX << ", \"clockY\": " << cfg.widgets.clockY << ",\n"
       << "    \"teleX\": " << cfg.widgets.teleX << ", \"teleY\": " << cfg.widgets.teleY << ",\n"
       << "    \"mediaX\": " << cfg.widgets.mediaX << ", \"mediaY\": " << cfg.widgets.mediaY << ",\n"
       << "    \"noteX\": " << cfg.widgets.noteX << ", \"noteY\": " << cfg.widgets.noteY << "\n"
       << "  },\n";

    os << "  \"dockPins\": [\n";
    for (size_t i = 0; i < cfg.dockPins.size(); ++i) {
        const auto& p = cfg.dockPins[i];
        os << "    {\"title\": " << JsonEscape(WideToUtf8(p.title))
           << ", \"targetPath\": " << JsonEscape(WideToUtf8(p.targetPath))
           << ", \"args\": " << JsonEscape(WideToUtf8(p.args))
           << ", \"isFolderStack\": " << (p.isFolderStack ? "true" : "false") << "}";
        if (i + 1 < cfg.dockPins.size()) os << ",";
        os << "\n";
    }
    os << "  ],\n";

    os << "  \"appRules\": [\n";
    for (size_t i = 0; i < cfg.appRules.size(); ++i) {
        const auto& r = cfg.appRules[i];
        os << "    {\"processName\": " << JsonEscape(WideToUtf8(r.processName))
           << ", \"mode\": " << static_cast<int>(r.mode) << "}";
        if (i + 1 < cfg.appRules.size()) os << ",";
        os << "\n";
    }
    os << "  ]\n";
    os << "}\n";
    return os.str();
}

bool DeserializeConfigJson(const std::string& json, AppConfig& outCfg) {
    JsonParser p(json);
    JsonVal root;
    if (!p.Parse(root) || root.type != JsonVal::Obj) return false;

    PopulateDefaultConfig(outCfg);
    int loadedVer = root.IntVal("configVersion", 1);
    outCfg.configVersion = 3;
    outCfg.activeThemeId = root.WStr("activeThemeId", outCfg.activeThemeId);
    outCfg.useCustomTheme = root.BoolVal("useCustomTheme", outCfg.useCustomTheme);
    if (const JsonVal* ct = root.Get("customTheme"); ct && ct->type == JsonVal::Obj) {
        ReadThemeFromObj(*ct, outCfg.customTheme);
    }

    int tier = root.IntVal("preferredTier", static_cast<int>(outCfg.preferredTier));
    outCfg.preferredTier = static_cast<RenderTier>(std::clamp(tier, -1, 3));
    outCfg.liveWallpaper = root.BoolVal("liveWallpaper", outCfg.liveWallpaper);
    outCfg.autoDayNight = root.BoolVal("autoDayNight", outCfg.autoDayNight);
    outCfg.musicReactive = root.BoolVal("musicReactive", outCfg.musicReactive);
    outCfg.clickRipples = root.BoolVal("clickRipples", outCfg.clickRipples);
    outCfg.glassCursors = root.BoolVal("glassCursors", outCfg.glassCursors);
    outCfg.glassSounds = root.BoolVal("glassSounds", outCfg.glassSounds);
    outCfg.windowGlassifier = root.BoolVal("windowGlassifier", outCfg.windowGlassifier);
    outCfg.hideNativeTaskbar = root.BoolVal("hideNativeTaskbar", outCfg.hideNativeTaskbar);
    outCfg.hideDesktopIconsOnIdle = root.BoolVal("hideDesktopIconsOnIdle", outCfg.hideDesktopIconsOnIdle);
    outCfg.autoPauseFullscreen = root.BoolVal("autoPauseFullscreen", outCfg.autoPauseFullscreen);
    outCfg.focusDimming = root.BoolVal("focusDimming", outCfg.focusDimming);
    outCfg.gamingFocusMode = root.BoolVal("gamingFocusMode", outCfg.gamingFocusMode);
    outCfg.dockAutoHide = root.BoolVal("dockAutoHide", outCfg.dockAutoHide);
    outCfg.dockScale = std::clamp(root.FloatVal("dockScale", outCfg.dockScale), 0.7f, 1.5f);
    outCfg.dockMagnification = std::clamp(root.FloatVal("dockMagnification", outCfg.dockMagnification), 1.0f, 2.0f);
    outCfg.autoStartTask = root.BoolVal("autoStartTask", outCfg.autoStartTask);
    outCfg.zeroFlashShellBoot = root.BoolVal("zeroFlashShellBoot", outCfg.zeroFlashShellBoot);
    outCfg.syncNativeWallpaper = root.BoolVal("syncNativeWallpaper", outCfg.syncNativeWallpaper);
    outCfg.restartBootSpeed = static_cast<BootSpeed>(std::clamp(root.IntVal("restartBootSpeed", 1), 0, 1));
    outCfg.cornerTopLeft = static_cast<HotCornerAction>(std::clamp(root.IntVal("cornerTopLeft", 1), 0, 5));
    outCfg.cornerTopRight = static_cast<HotCornerAction>(std::clamp(root.IntVal("cornerTopRight", 2), 0, 5));
    outCfg.cornerBottomLeft = static_cast<HotCornerAction>(std::clamp(root.IntVal("cornerBottomLeft", 4), 0, 5));
    outCfg.cornerBottomRight = static_cast<HotCornerAction>(std::clamp(root.IntVal("cornerBottomRight", 3), 0, 5));

    if (const JsonVal* w = root.Get("widgets"); w && w->type == JsonVal::Obj) {
        outCfg.widgets.enabled = w->BoolVal("enabled", outCfg.widgets.enabled);
        outCfg.widgets.showClock = w->BoolVal("showClock", outCfg.widgets.showClock);
        outCfg.widgets.showTelemetry = w->BoolVal("showTelemetry", outCfg.widgets.showTelemetry);
        outCfg.widgets.showNowPlaying = w->BoolVal("showNowPlaying", outCfg.widgets.showNowPlaying);
        outCfg.widgets.showStickyNote = w->BoolVal("showStickyNote", outCfg.widgets.showStickyNote);
        outCfg.widgets.showWeather = w->BoolVal("showWeather", outCfg.widgets.showWeather);
        outCfg.widgets.weatherCity = w->WStr("weatherCity", outCfg.widgets.weatherCity);
        outCfg.widgets.stickyNoteText = w->WStr("stickyNoteText", outCfg.widgets.stickyNoteText);
        outCfg.widgets.clockX = w->FloatVal("clockX", outCfg.widgets.clockX);
        outCfg.widgets.clockY = w->FloatVal("clockY", outCfg.widgets.clockY);
        outCfg.widgets.teleX = w->FloatVal("teleX", outCfg.widgets.teleX);
        outCfg.widgets.teleY = w->FloatVal("teleY", outCfg.widgets.teleY);
        outCfg.widgets.mediaX = w->FloatVal("mediaX", outCfg.widgets.mediaX);
        outCfg.widgets.mediaY = w->FloatVal("mediaY", outCfg.widgets.mediaY);
        outCfg.widgets.noteX = w->FloatVal("noteX", outCfg.widgets.noteX);
        outCfg.widgets.noteY = w->FloatVal("noteY", outCfg.widgets.noteY);
    }

    if (const JsonVal* dp = root.Get("dockPins"); dp && dp->type == JsonVal::Arr && !dp->arr.empty()) {
        outCfg.dockPins.clear();
        for (const auto& item : dp->arr) {
            if (item.type == JsonVal::Obj) {
                DockPinnedApp pin;
                pin.title = item.WStr("title");
                pin.targetPath = item.WStr("targetPath");
                pin.args = item.WStr("args");
                pin.isFolderStack = item.BoolVal("isFolderStack", false);
                if (!pin.targetPath.empty()) outCfg.dockPins.push_back(std::move(pin));
            }
        }
    }

    if (const JsonVal* ar = root.Get("appRules"); ar && ar->type == JsonVal::Arr) {
        outCfg.appRules.clear();
        for (const auto& item : ar->arr) {
            if (item.type == JsonVal::Obj) {
                AppGlassRule r;
                r.processName = item.WStr("processName");
                r.mode = static_cast<GlassRuleMode>(std::clamp(item.IntVal("mode", 0), 0, 2));
                if (!r.processName.empty()) outCfg.appRules.push_back(std::move(r));
            }
        }
    }

    // Migrate v1 configs to clean macOS overhaul defaults once
    if (loadedVer < 2) {
        outCfg.hideDesktopIconsOnIdle = true;
        outCfg.hideNativeTaskbar = true;
        outCfg.windowGlassifier = true;
        outCfg.widgets.showTelemetry = false;
        outCfg.widgets.showStickyNote = false;
        outCfg.widgets.mediaY = 216.0f;
        for (auto& pin : outCfg.dockPins) {
            if (pin.title == L"Files") pin.title = L"Finder";
            if (pin.title == L"Edge") pin.title = L"Safari";
        }
    }
    if (loadedVer < 3) {
        outCfg.liveWallpaper = false;
        outCfg.syncNativeWallpaper = true;
    }
    return true;
}

bool SaveConfig(const AppConfig& cfg) {
    const std::wstring dir = GetLequDataDir();
    const std::wstring tmpPath = dir + L"\\config.json.tmp";
    const std::wstring dstPath = dir + L"\\config.json";
    const std::string data = SerializeConfigJson(cfg);

    {
        std::ofstream f(tmpPath, std::ios::binary | std::ios::trunc);
        if (!f) return false;
        f.write(data.data(), static_cast<std::streamsize>(data.size()));
        f.flush();
        if (!f) return false;
    }
    return MoveFileExW(tmpPath.c_str(), dstPath.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
}

bool LoadConfig(AppConfig& outCfg) {
    const std::wstring path = GetLequDataDir() + L"\\config.json";
    std::ifstream f(path, std::ios::binary);
    if (!f) {
        PopulateDefaultConfig(outCfg);
        return false;
    }
    std::ostringstream ss;
    ss << f.rdbuf();
    if (!DeserializeConfigJson(ss.str(), outCfg)) {
        PopulateDefaultConfig(outCfg);
        return false;
    }
    if (loadedVer < 3) {
        outCfg.liveWallpaper = false;
        outCfg.syncNativeWallpaper = true;
    }
    return true;
}

} // namespace lequ
