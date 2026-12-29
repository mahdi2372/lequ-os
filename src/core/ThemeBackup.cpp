#include "ThemeBackup.hpp"
#include "Types.hpp"
#include <windows.h>
#include <shellapi.h>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace fs = std::filesystem;

namespace lequ {

namespace {

const wchar_t* kCursorKeys[] = {
    L"", L"Arrow", L"Help", L"AppStarting", L"Wait", L"Crosshair", L"IBeam",
    L"NWPen", L"No", L"SizeNS", L"SizeWE", L"SizeNWSE", L"SizeNESW", L"SizeAll",
    L"UpArrow", L"Hand"
};

bool RegReadDword(HKEY root, const wchar_t* subkey, const wchar_t* name, uint32_t& outVal) {
    DWORD type = 0, data = 0, size = sizeof(data);
    if (RegGetValueW(root, subkey, name, RRF_RT_REG_DWORD, &type, &data, &size) == ERROR_SUCCESS) {
        outVal = data;
        return true;
    }
    return false;
}

bool RegReadString(HKEY root, const wchar_t* subkey, const wchar_t* name, std::wstring& outVal) {
    DWORD type = 0, size = 0;
    const wchar_t* valName = (name && name[0] == L'\0') ? nullptr : name;
    if (RegGetValueW(root, subkey, valName, RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ | RRF_NOEXPAND, &type, nullptr, &size) != ERROR_SUCCESS || size == 0) {
        return false;
    }
    std::wstring buf(size / sizeof(wchar_t), L'\0');
    if (RegGetValueW(root, subkey, valName, RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ | RRF_NOEXPAND, &type, buf.data(), &size) != ERROR_SUCCESS) {
        return false;
    }
    while (!buf.empty() && buf.back() == L'\0') buf.pop_back();
    outVal = std::move(buf);
    return true;
}

bool RegReadBinary(HKEY root, const wchar_t* subkey, const wchar_t* name, std::vector<uint8_t>& out) {
    DWORD type = 0, size = 0;
    if (RegGetValueW(root, subkey, name, RRF_RT_REG_BINARY, &type, nullptr, &size) != ERROR_SUCCESS || size == 0) {
        return false;
    }
    out.resize(size);
    return RegGetValueW(root, subkey, name, RRF_RT_REG_BINARY, &type, out.data(), &size) == ERROR_SUCCESS;
}

bool RegWriteDword(HKEY root, const wchar_t* subkey, const wchar_t* name, uint32_t val) {
    HKEY hKey = nullptr;
    if (RegCreateKeyExW(root, subkey, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &hKey, nullptr) != ERROR_SUCCESS) return false;
    LONG r = RegSetValueExW(hKey, name, 0, REG_DWORD, reinterpret_cast<const BYTE*>(&val), sizeof(val));
    RegCloseKey(hKey);
    return r == ERROR_SUCCESS;
}

bool RegWriteString(HKEY root, const wchar_t* subkey, const wchar_t* name, const std::wstring& val, DWORD type = REG_SZ) {
    HKEY hKey = nullptr;
    if (RegCreateKeyExW(root, subkey, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &hKey, nullptr) != ERROR_SUCCESS) return false;
    const wchar_t* valName = (name && name[0] == L'\0') ? nullptr : name;
    DWORD bytes = static_cast<DWORD>((val.size() + 1) * sizeof(wchar_t));
    LONG r = RegSetValueExW(hKey, valName, 0, type, reinterpret_cast<const BYTE*>(val.c_str()), bytes);
    RegCloseKey(hKey);
    return r == ERROR_SUCCESS;
}

bool RegDeleteVal(HKEY root, const wchar_t* subkey, const wchar_t* name) {
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(root, subkey, 0, KEY_SET_VALUE, &hKey) != ERROR_SUCCESS) return false;
    const wchar_t* valName = (name && name[0] == L'\0') ? nullptr : name;
    LONG r = RegDeleteValueW(hKey, valName);
    RegCloseKey(hKey);
    return r == ERROR_SUCCESS || r == ERROR_FILE_NOT_FOUND;
}

std::string BytesToHex(const std::vector<uint8_t>& data) {
    static const char* kHex = "0123456789ABCDEF";
    std::string out;
    out.reserve(data.size() * 2);
    for (uint8_t b : data) {
        out.push_back(kHex[(b >> 4) & 0xF]);
        out.push_back(kHex[b & 0xF]);
    }
    return out;
}

std::vector<uint8_t> HexToBytes(const std::string& hex) {
    std::vector<uint8_t> out;
    if (hex.size() % 2 != 0) return out;
    out.reserve(hex.size() / 2);
    auto nib = [](char c) -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return -1;
    };
    for (size_t i = 0; i < hex.size(); i += 2) {
        int hi = nib(hex[i]), lo = nib(hex[i + 1]);
        if (hi < 0 || lo < 0) return {};
        out.push_back(static_cast<uint8_t>((hi << 4) | lo));
    }
    return out;
}

std::string JsonEsc(const std::string& s) {
    std::string out = "\"";
    for (unsigned char c : s) {
        if (c == '"') out += "\\\"";
        else if (c == '\\') out += "\\\\";
        else if (c == '\n') out += "\\n";
        else if (c == '\r') out += "\\r";
        else if (c == '\t') out += "\\t";
        else if (c < 0x20) {
            char b[8]; std::snprintf(b, sizeof(b), "\\u%04x", c); out += b;
        } else out.push_back(static_cast<char>(c));
    }
    out.push_back('"');
    return out;
}

bool ExtractStrField(const std::string& src, const std::string& key, std::string& out) {
    std::string needle = "\"" + key + "\": \"";
    size_t pos = src.find(needle);
    if (pos == std::string::npos) return false;
    pos += needle.size();
    out.clear();
    while (pos < src.size()) {
        char c = src[pos++];
        if (c == '"') return true;
        if (c == '\\' && pos < src.size()) {
            char esc = src[pos++];
            if (esc == 'n') out.push_back('\n');
            else if (esc == 'r') out.push_back('\r');
            else if (esc == 't') out.push_back('\t');
            else out.push_back(esc);
        } else {
            out.push_back(c);
        }
    }
    return false;
}

bool ExtractNumField(const std::string& src, const std::string& key, uint64_t& out) {
    std::string needle = "\"" + key + "\": ";
    size_t pos = src.find(needle);
    if (pos == std::string::npos) return false;
    pos += needle.size();
    out = std::strtoull(src.c_str() + pos, nullptr, 10);
    return true;
}

bool ExtractBoolField(const std::string& src, const std::string& key, bool& out) {
    std::string needle = "\"" + key + "\": ";
    size_t pos = src.find(needle);
    if (pos == std::string::npos) return false;
    pos += needle.size();
    out = (src.compare(pos, 4, "true") == 0);
    return true;
}

std::wstring GetBackupPath() {
    return GetLequDataDir() + L"\\backup_state.json";
}

} // namespace

std::string SerializeBackupJson(const WindowsBackupState& s) {
    std::ostringstream os;
    os << "{\n";
    os << "  \"valid\": " << (s.valid ? "true" : "false") << ",\n";
    os << "  \"hadWallpaper\": " << (s.hadWallpaper ? "true" : "false") << ",\n";
    os << "  \"wallpaper\": " << JsonEsc(WideToUtf8(s.wallpaper)) << ",\n";
    os << "  \"wallpaperStyle\": " << JsonEsc(WideToUtf8(s.wallpaperStyle)) << ",\n";
    os << "  \"tileWallpaper\": " << JsonEsc(WideToUtf8(s.tileWallpaper)) << ",\n";
    os << "  \"appsUseLightTheme\": " << s.appsUseLightTheme << ",\n";
    os << "  \"systemUsesLightTheme\": " << s.systemUsesLightTheme << ",\n";
    os << "  \"enableTransparency\": " << s.enableTransparency << ",\n";
    os << "  \"colorPrevalence\": " << s.colorPrevalence << ",\n";
    os << "  \"dwmColorPrevalence\": " << s.dwmColorPrevalence << ",\n";
    os << "  \"accentColor\": " << s.accentColor << ",\n";
    os << "  \"colorizationColor\": " << s.colorizationColor << ",\n";
    os << "  \"hadAccentColor\": " << (s.hadAccentColor ? "true" : "false") << ",\n";
    os << "  \"hadColorizationColor\": " << (s.hadColorizationColor ? "true" : "false") << ",\n";
    os << "  \"hideIcons\": " << s.hideIcons << ",\n";
    os << "  \"explorerCompactMode\": " << s.explorerCompactMode << ",\n";
    os << "  \"explorerAutoCheckSelect\": " << s.explorerAutoCheckSelect << ",\n";
    os << "  \"consoleForceV2\": " << s.consoleForceV2 << ",\n";
    os << "  \"consoleWindowAlpha\": " << s.consoleWindowAlpha << ",\n";
    os << "  \"hadConsoleWindowAlpha\": " << (s.hadConsoleWindowAlpha ? "true" : "false") << ",\n";
    os << "  \"workLeft\": " << s.workLeft << ",\n";
    os << "  \"workTop\": " << s.workTop << ",\n";
    os << "  \"workRight\": " << s.workRight << ",\n";
    os << "  \"workBottom\": " << s.workBottom << ",\n";
    os << "  \"hadWorkArea\": " << (s.hadWorkArea ? "true" : "false") << ",\n";
    os << "  \"wtSettingsOrigin\": " << JsonEsc(WideToUtf8(s.wtSettingsOrigin)) << ",\n";
    os << "  \"taskbarStuckRects3Hex\": " << JsonEsc(BytesToHex(s.taskbarStuckRects3)) << ",\n";
    os << "  \"runEntryExisted\": " << (s.runEntryExisted ? "true" : "false") << ",\n";
    os << "  \"originalRunValue\": " << JsonEsc(WideToUtf8(s.originalRunValue)) << ",\n";
    os << "  \"winlogonShell\": " << JsonEsc(WideToUtf8(s.winlogonShell)) << ",\n";
    os << "  \"winlogonUserinit\": " << JsonEsc(WideToUtf8(s.winlogonUserinit)) << ",\n";
    os << "  \"modifiedWinlogonShell\": " << (s.modifiedWinlogonShell ? "true" : "false") << ",\n";
    os << "  \"activeSessionFlag\": " << (s.activeSessionFlag ? "true" : "false") << ",\n";
    os << "  \"cursors\": [\n";
    for (size_t i = 0; i < s.cursors.size(); ++i) {
        os << "    {\"name\": " << JsonEsc(WideToUtf8(s.cursors[i].valueName))
           << ", \"val\": " << JsonEsc(WideToUtf8(s.cursors[i].valueData))
           << ", \"existed\": " << (s.cursors[i].existed ? "true" : "false") << "}";
        if (i + 1 < s.cursors.size()) os << ",";
        os << "\n";
    }
    os << "  ]\n}\n";
    return os.str();
}

bool DeserializeBackupJson(const std::string& json, WindowsBackupState& out) {
    out = WindowsBackupState{};
    if (!ExtractBoolField(json, "valid", out.valid)) return false;
    ExtractBoolField(json, "hadWallpaper", out.hadWallpaper);
    std::string tmp;
    if (ExtractStrField(json, "wallpaper", tmp)) out.wallpaper = Utf8ToWide(tmp);
    if (ExtractStrField(json, "wallpaperStyle", tmp)) out.wallpaperStyle = Utf8ToWide(tmp);
    if (ExtractStrField(json, "tileWallpaper", tmp)) out.tileWallpaper = Utf8ToWide(tmp);

    uint64_t n = 0;
    if (ExtractNumField(json, "appsUseLightTheme", n)) out.appsUseLightTheme = static_cast<uint32_t>(n);
    if (ExtractNumField(json, "systemUsesLightTheme", n)) out.systemUsesLightTheme = static_cast<uint32_t>(n);
    if (ExtractNumField(json, "enableTransparency", n)) out.enableTransparency = static_cast<uint32_t>(n);
    if (ExtractNumField(json, "colorPrevalence", n)) out.colorPrevalence = static_cast<uint32_t>(n);
    if (ExtractNumField(json, "dwmColorPrevalence", n)) out.dwmColorPrevalence = static_cast<uint32_t>(n);
    if (ExtractNumField(json, "accentColor", n)) out.accentColor = static_cast<uint32_t>(n);
    if (ExtractNumField(json, "colorizationColor", n)) out.colorizationColor = static_cast<uint32_t>(n);
    ExtractBoolField(json, "hadAccentColor", out.hadAccentColor);
    ExtractBoolField(json, "hadColorizationColor", out.hadColorizationColor);
    if (ExtractNumField(json, "hideIcons", n)) out.hideIcons = static_cast<uint32_t>(n);
    if (ExtractNumField(json, "explorerCompactMode", n)) out.explorerCompactMode = static_cast<uint32_t>(n);
    if (ExtractNumField(json, "explorerAutoCheckSelect", n)) out.explorerAutoCheckSelect = static_cast<uint32_t>(n);
    if (ExtractNumField(json, "consoleForceV2", n)) out.consoleForceV2 = static_cast<uint32_t>(n);
    if (ExtractNumField(json, "consoleWindowAlpha", n)) out.consoleWindowAlpha = static_cast<uint32_t>(n);
    ExtractBoolField(json, "hadConsoleWindowAlpha", out.hadConsoleWindowAlpha);
    if (ExtractNumField(json, "workLeft", n)) out.workLeft = static_cast<long>(static_cast<int64_t>(n));
    if (ExtractNumField(json, "workTop", n)) out.workTop = static_cast<long>(static_cast<int64_t>(n));
    if (ExtractNumField(json, "workRight", n)) out.workRight = static_cast<long>(static_cast<int64_t>(n));
    if (ExtractNumField(json, "workBottom", n)) out.workBottom = static_cast<long>(static_cast<int64_t>(n));
    ExtractBoolField(json, "hadWorkArea", out.hadWorkArea);
    if (ExtractStrField(json, "wtSettingsOrigin", tmp)) out.wtSettingsOrigin = Utf8ToWide(tmp);
    if (ExtractStrField(json, "taskbarStuckRects3Hex", tmp)) out.taskbarStuckRects3 = HexToBytes(tmp);
    ExtractBoolField(json, "runEntryExisted", out.runEntryExisted);
    if (ExtractStrField(json, "originalRunValue", tmp)) out.originalRunValue = Utf8ToWide(tmp);
    if (ExtractStrField(json, "winlogonShell", tmp)) out.winlogonShell = Utf8ToWide(tmp);
    if (ExtractStrField(json, "winlogonUserinit", tmp)) out.winlogonUserinit = Utf8ToWide(tmp);
    ExtractBoolField(json, "modifiedWinlogonShell", out.modifiedWinlogonShell);
    ExtractBoolField(json, "activeSessionFlag", out.activeSessionFlag);

    size_t arrPos = json.find("\"cursors\": [");
    if (arrPos != std::string::npos) {
        size_t p = arrPos;
        while (true) {
            size_t objStart = json.find('{', p);
            size_t arrEnd = json.find(']', p);
            if (objStart == std::string::npos || (arrEnd != std::string::npos && objStart > arrEnd)) break;
            size_t objEnd = json.find('}', objStart);
            if (objEnd == std::string::npos) break;
            std::string item = json.substr(objStart, objEnd - objStart + 1);
            WindowsBackupState::CursorEntry ce;
            std::string name, val;
            ExtractStrField(item, "name", name);
            ExtractStrField(item, "val", val);
            ExtractBoolField(item, "existed", ce.existed);
            ce.valueName = Utf8ToWide(name);
            ce.valueData = Utf8ToWide(val);
            out.cursors.push_back(std::move(ce));
            p = objEnd + 1;
        }
    }
    return true;
}

bool LoadBackupState(WindowsBackupState& outState) {
    std::ifstream f(GetBackupPath(), std::ios::binary);
    if (!f) return false;
    std::ostringstream ss;
    ss << f.rdbuf();
    return DeserializeBackupJson(ss.str(), outState);
}

bool SaveBackupState(const WindowsBackupState& state) {
    const std::wstring dir = GetLequDataDir();
    const std::wstring tmpPath = dir + L"\\backup_state.json.tmp";
    const std::wstring dstPath = GetBackupPath();
    const std::string data = SerializeBackupJson(state);
    {
        std::ofstream f(tmpPath, std::ios::binary | std::ios::trunc);
        if (!f) return false;
        f.write(data.data(), static_cast<std::streamsize>(data.size()));
        f.flush();
        if (!f) return false;
    }
    return MoveFileExW(tmpPath.c_str(), dstPath.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
}

bool CaptureBackupIfNeeded() {
    WindowsBackupState existing;
    if (LoadBackupState(existing) && existing.valid) {
        return true; // Preserve true original pre-Lequ Windows snapshot!
    }

    WindowsBackupState s{};
    s.valid = true;

    std::wstring wp;
    if (RegReadString(HKEY_CURRENT_USER, L"Control Panel\\Desktop", L"Wallpaper", wp)) {
        s.hadWallpaper = true;
        s.wallpaper = wp;
    }
    RegReadString(HKEY_CURRENT_USER, L"Control Panel\\Desktop", L"WallpaperStyle", s.wallpaperStyle);
    RegReadString(HKEY_CURRENT_USER, L"Control Panel\\Desktop", L"TileWallpaper", s.tileWallpaper);

    const wchar_t* kPers = L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize";
    RegReadDword(HKEY_CURRENT_USER, kPers, L"AppsUseLightTheme", s.appsUseLightTheme);
    RegReadDword(HKEY_CURRENT_USER, kPers, L"SystemUsesLightTheme", s.systemUsesLightTheme);
    RegReadDword(HKEY_CURRENT_USER, kPers, L"EnableTransparency", s.enableTransparency);
    RegReadDword(HKEY_CURRENT_USER, kPers, L"ColorPrevalence", s.colorPrevalence);

    const wchar_t* kDwm = L"SOFTWARE\\Microsoft\\Windows\\DWM";
    RegReadDword(HKEY_CURRENT_USER, kDwm, L"ColorPrevalence", s.dwmColorPrevalence);
    s.hadAccentColor = RegReadDword(HKEY_CURRENT_USER, kDwm, L"AccentColor", s.accentColor);
    s.hadColorizationColor = RegReadDword(HKEY_CURRENT_USER, kDwm, L"ColorizationColor", s.colorizationColor);

    const wchar_t* kAdv = L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Advanced";
    RegReadDword(HKEY_CURRENT_USER, kAdv, L"HideIcons", s.hideIcons);
    RegReadDword(HKEY_CURRENT_USER, kAdv, L"UseCompactMode", s.explorerCompactMode);
    RegReadDword(HKEY_CURRENT_USER, kAdv, L"AutoCheckSelect", s.explorerAutoCheckSelect);
    RegReadDword(HKEY_CURRENT_USER, L"Console", L"ForceV2", s.consoleForceV2);
    s.hadConsoleWindowAlpha = RegReadDword(HKEY_CURRENT_USER, L"Console", L"WindowAlpha", s.consoleWindowAlpha);

    RECT wa{};
    if (SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0)) {
        s.hadWorkArea = true;
        s.workLeft = wa.left; s.workTop = wa.top; s.workRight = wa.right; s.workBottom = wa.bottom;
    }

    RegReadBinary(HKEY_CURRENT_USER, L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Explorer\\StuckRects3", L"Settings", s.taskbarStuckRects3);

    for (const wchar_t* ck : kCursorKeys) {
        WindowsBackupState::CursorEntry ce;
        ce.valueName = ck;
        ce.existed = RegReadString(HKEY_CURRENT_USER, L"Control Panel\\Cursors", ck, ce.valueData);
        s.cursors.push_back(std::move(ce));
    }

    s.runEntryExisted = RegReadString(HKEY_CURRENT_USER, L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Run", L"LequOS", s.originalRunValue);
    RegReadString(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\Winlogon", L"Shell", s.winlogonShell);
    if (s.winlogonShell.empty()) s.winlogonShell = L"explorer.exe";
    RegReadString(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\Winlogon", L"Userinit", s.winlogonUserinit);
    if (s.winlogonUserinit.empty()) s.winlogonUserinit = L"C:\\Windows\\system32\\userinit.exe,";

    return SaveBackupState(s);
}

void SetActiveSessionFlag(bool active) {
    WindowsBackupState s;
    if (LoadBackupState(s) && s.valid) {
        s.activeSessionFlag = active;
        SaveBackupState(s);
    }
}

bool WasPreviousSessionUnclean() {
    WindowsBackupState s;
    return LoadBackupState(s) && s.valid && s.activeSessionFlag;
}

bool RestoreOriginalWindowsState() {
    WindowsBackupState s;
    if (!LoadBackupState(s) || !s.valid) {
        // Fallback: ensure taskbar & cursors & desktop icons are visible
        RegWriteDword(HKEY_CURRENT_USER, L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Advanced", L"HideIcons", 0);
        SystemParametersInfoW(SPI_SETCURSORS, 0, nullptr, SPIF_SENDCHANGE);
        return false;
    }

    const wchar_t* kPers = L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize";
    RegWriteDword(HKEY_CURRENT_USER, kPers, L"AppsUseLightTheme", s.appsUseLightTheme);
    RegWriteDword(HKEY_CURRENT_USER, kPers, L"SystemUsesLightTheme", s.systemUsesLightTheme);
    RegWriteDword(HKEY_CURRENT_USER, kPers, L"EnableTransparency", s.enableTransparency);
    RegWriteDword(HKEY_CURRENT_USER, kPers, L"ColorPrevalence", s.colorPrevalence);

    const wchar_t* kDwm = L"SOFTWARE\\Microsoft\\Windows\\DWM";
    RegWriteDword(HKEY_CURRENT_USER, kDwm, L"ColorPrevalence", s.dwmColorPrevalence);
    if (s.hadAccentColor) RegWriteDword(HKEY_CURRENT_USER, kDwm, L"AccentColor", s.accentColor);
    else RegDeleteVal(HKEY_CURRENT_USER, kDwm, L"AccentColor");
    if (s.hadColorizationColor) RegWriteDword(HKEY_CURRENT_USER, kDwm, L"ColorizationColor", s.colorizationColor);
    else RegDeleteVal(HKEY_CURRENT_USER, kDwm, L"ColorizationColor");

    const wchar_t* kAdv = L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Advanced";
    RegWriteDword(HKEY_CURRENT_USER, kAdv, L"HideIcons", s.hideIcons);
    RegWriteDword(HKEY_CURRENT_USER, kAdv, L"UseCompactMode", s.explorerCompactMode);
    RegWriteDword(HKEY_CURRENT_USER, kAdv, L"AutoCheckSelect", s.explorerAutoCheckSelect);
    RegWriteDword(HKEY_CURRENT_USER, L"Console", L"ForceV2", s.consoleForceV2);
    if (s.hadConsoleWindowAlpha) RegWriteDword(HKEY_CURRENT_USER, L"Console", L"WindowAlpha", s.consoleWindowAlpha);
    else RegDeleteVal(HKEY_CURRENT_USER, L"Console", L"WindowAlpha");

    const std::wstring wtBak = GetLequDataDir() + L"\\wt_settings_backup.json";
    if (!s.wtSettingsOrigin.empty() && fs::exists(wtBak)) {
        CopyFileW(wtBak.c_str(), s.wtSettingsOrigin.c_str(), FALSE);
        fs::remove(wtBak);
    }

    if (!s.taskbarStuckRects3.empty()) {
        HKEY hKey = nullptr;
        if (RegCreateKeyExW(HKEY_CURRENT_USER, L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Explorer\\StuckRects3",
                            0, nullptr, 0, KEY_SET_VALUE, nullptr, &hKey, nullptr) == ERROR_SUCCESS) {
            RegSetValueExW(hKey, L"Settings", 0, REG_BINARY, s.taskbarStuckRects3.data(),
                           static_cast<DWORD>(s.taskbarStuckRects3.size()));
            RegCloseKey(hKey);
        }
    }

    for (const auto& ce : s.cursors) {
        if (ce.existed) {
            RegWriteString(HKEY_CURRENT_USER, L"Control Panel\\Cursors", ce.valueName.c_str(), ce.valueData, REG_EXPAND_SZ);
        } else {
            RegDeleteVal(HKEY_CURRENT_USER, L"Control Panel\\Cursors", ce.valueName.c_str());
        }
    }
    SystemParametersInfoW(SPI_SETCURSORS, 0, nullptr, SPIF_UPDATEINIFILE | SPIF_SENDCHANGE);

    RegWriteString(HKEY_CURRENT_USER, L"Control Panel\\Desktop", L"WallpaperStyle", s.wallpaperStyle);
    RegWriteString(HKEY_CURRENT_USER, L"Control Panel\\Desktop", L"TileWallpaper", s.tileWallpaper);
    if (s.hadWallpaper) {
        SystemParametersInfoW(SPI_SETDESKWALLPAPER, 0, const_cast<wchar_t*>(s.wallpaper.c_str()),
                              SPIF_UPDATEINIFILE | SPIF_SENDCHANGE);
    }

    if (!s.runEntryExisted) {
        RegDeleteVal(HKEY_CURRENT_USER, L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Run", L"LequOS");
    } else {
        RegWriteString(HKEY_CURRENT_USER, L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Run", L"LequOS", s.originalRunValue);
    }

    // Ensure native Windows taskbar & work area are visible and unclipped again
    APPBARDATA abd{};
    abd.cbSize = sizeof(abd);
    abd.lParam = ABS_ALWAYSONTOP;
    SHAppBarMessage(ABM_SETSTATE, &abd);

    if (HWND tb = FindWindowW(L"Shell_TrayWnd", nullptr)) {
        SetWindowRgn(tb, nullptr, TRUE);
        ShowWindow(tb, SW_SHOW);
    }
    if (HWND tb2 = FindWindowW(L"Shell_SecondaryTrayWnd", nullptr)) {
        SetWindowRgn(tb2, nullptr, TRUE);
        ShowWindow(tb2, SW_SHOW);
    }
    if (s.hadWorkArea && s.workRight > s.workLeft && s.workBottom > s.workTop) {
        RECT wa{ s.workLeft, s.workTop, s.workRight, s.workBottom };
        SystemParametersInfoW(SPI_SETWORKAREA, 0, &wa, SPIF_SENDCHANGE);
    }

    SendNotifyMessageW(HWND_BROADCAST, WM_SETTINGCHANGE, 0, reinterpret_cast<LPARAM>(L"ImmersiveColorSet"));
    SendNotifyMessageW(HWND_BROADCAST, WM_SETTINGCHANGE, 0, reinterpret_cast<LPARAM>(L"Policy"));

    std::error_code ec;
    fs::remove(GetBackupPath(), ec);
    return true;
}

} // namespace lequ
