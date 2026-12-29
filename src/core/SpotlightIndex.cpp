#include "SpotlightIndex.hpp"
#include <windows.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cwchar>
#include <cwctype>
#include <filesystem>
#include <thread>
#include <unordered_set>

namespace fs = std::filesystem;

namespace lequ {

namespace {

std::wstring ToLower(std::wstring s) {
    for (wchar_t& c : s) c = static_cast<wchar_t>(std::towlower(c));
    return s;
}

std::wstring Trim(const std::wstring& s) {
    size_t a = 0, b = s.size();
    while (a < b && std::iswspace(s[a])) ++a;
    while (b > a && std::iswspace(s[b - 1])) --b;
    return s.substr(a, b - a);
}

// Recursive descent math parser supporting +, -, *, /, ^, %, (), sqrt, sin, cos, abs
class MathParser {
    const std::wstring& s_;
    size_t p_ = 0;

    void Skip() { while (p_ < s_.size() && std::iswspace(s_[p_])) ++p_; }
    bool Eat(wchar_t c) { Skip(); if (p_ < s_.size() && s_[p_] == c) { ++p_; return true; } return false; }

    bool ParseFactor(double& out) {
        Skip();
        if (Eat(L'+')) return ParseFactor(out);
        if (Eat(L'-')) { if (!ParseFactor(out)) return false; out = -out; return true; }
        if (Eat(L'(')) {
            if (!ParseExpr(out)) return false;
            return Eat(L')');
        }
        if (p_ < s_.size() && std::iswalpha(s_[p_])) {
            size_t st = p_;
            while (p_ < s_.size() && std::iswalpha(s_[p_])) ++p_;
            std::wstring fn = ToLower(s_.substr(st, p_ - st));
            if (fn == L"pi") { out = 3.14159265358979323846; return true; }
            if (fn == L"e") { out = 2.71828182845904523536; return true; }
            if (!Eat(L'(')) return false;
            double arg = 0.0;
            if (!ParseExpr(arg) || !Eat(L')')) return false;
            if (fn == L"sqrt") { if (arg < 0) return false; out = std::sqrt(arg); return true; }
            if (fn == L"abs") { out = std::fabs(arg); return true; }
            if (fn == L"sin") { out = std::sin(arg); return true; }
            if (fn == L"cos") { out = std::cos(arg); return true; }
            if (fn == L"tan") { out = std::tan(arg); return true; }
            return false;
        }
        if (p_ < s_.size() && (std::iswdigit(s_[p_]) || s_[p_] == L'.')) {
            size_t st = p_;
            bool dot = false;
            while (p_ < s_.size() && (std::iswdigit(s_[p_]) || (!dot && s_[p_] == L'.'))) {
                if (s_[p_] == L'.') dot = true;
                ++p_;
            }
            out = std::wcstod(s_.substr(st, p_ - st).c_str(), nullptr);
            return true;
        }
        return false;
    }

    bool ParsePower(double& out) {
        if (!ParseFactor(out)) return false;
        if (Eat(L'^')) {
            double rhs = 0.0;
            if (!ParsePower(rhs)) return false;
            out = std::pow(out, rhs);
        }
        return true;
    }

    bool ParseTerm(double& out) {
        if (!ParsePower(out)) return false;
        while (true) {
            if (Eat(L'*')) {
                double rhs = 0.0; if (!ParsePower(rhs)) return false; out *= rhs;
            } else if (Eat(L'/')) {
                double rhs = 0.0; if (!ParsePower(rhs) || std::fabs(rhs) < 1e-12) return false; out /= rhs;
            } else if (Eat(L'%')) {
                double rhs = 0.0; if (!ParsePower(rhs) || std::fabs(rhs) < 1e-12) return false; out = std::fmod(out, rhs);
            } else break;
        }
        return true;
    }

public:
    explicit MathParser(const std::wstring& s) : s_(s) {}
    bool ParseExpr(double& out) {
        if (!ParseTerm(out)) return false;
        while (true) {
            if (Eat(L'+')) {
                double rhs = 0.0; if (!ParseTerm(rhs)) return false; out += rhs;
            } else if (Eat(L'-')) {
                double rhs = 0.0; if (!ParseTerm(rhs)) return false; out -= rhs;
            } else break;
        }
        return true;
    }
    bool AtEnd() { Skip(); return p_ == s_.size(); }
};

std::wstring FormatNum(double v) {
    wchar_t buf[64];
    if (std::fabs(v - std::round(v)) < 1e-9 && std::fabs(v) < 1e14) {
        std::swprintf(buf, 64, L"%.0f", std::round(v));
    } else {
        std::swprintf(buf, 64, L"%.4f", v);
        std::wstring s(buf);
        while (!s.empty() && s.back() == L'0') s.pop_back();
        if (!s.empty() && s.back() == L'.') s.pop_back();
        return s;
    }
    return buf;
}

bool TryResolveShortcut(const std::wstring& lnkPath, std::wstring& outTarget) {
    IShellLinkW* link = nullptr;
    IPersistFile* pf = nullptr;
    bool ok = false;
    if (SUCCEEDED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_IShellLinkW,
                                   reinterpret_cast<void**>(&link))) && link) {
        if (SUCCEEDED(link->QueryInterface(IID_IPersistFile, reinterpret_cast<void**>(&pf))) && pf) {
            if (SUCCEEDED(pf->Load(lnkPath.c_str(), STGM_READ))) {
                wchar_t target[MAX_PATH]{};
                if (SUCCEEDED(link->GetPath(target, MAX_PATH, nullptr, SLGP_RAWPATH)) && target[0] != L'\0') {
                    outTarget = target;
                    ok = true;
                }
            }
            pf->Release();
        }
        link->Release();
    }
    return ok;
}

void ScanLnkFolder(const std::wstring& folder, std::vector<SpotlightEntry>& out, std::unordered_set<std::wstring>& seen) {
    std::error_code ec;
    if (!fs::exists(folder, ec)) return;
    for (auto it = fs::recursive_directory_iterator(folder, fs::directory_options::skip_permission_denied, ec);
         it != fs::recursive_directory_iterator(); ++it) {
        if (ec) continue;
        if (!it->is_regular_file(ec)) continue;
        auto ext = ToLower(it->path().extension().wstring());
        if (ext == L".lnk") {
            std::wstring name = it->path().stem().wstring();
            std::wstring low = ToLower(name);
            if (low.find(L"uninstall") != std::wstring::npos || low.find(L"readme") != std::wstring::npos) continue;
            if (seen.insert(low).second) {
                std::wstring resolved;
                if (!TryResolveShortcut(it->path().wstring(), resolved)) resolved = it->path().wstring();
                out.push_back({ SpotlightEntry::Kind::App, name, resolved, it->path().wstring() });
            }
        }
    }
}

const std::vector<SpotlightEntry>& BuiltinCommands() {
    static const std::vector<SpotlightEntry> cmds = {
        { SpotlightEntry::Kind::Command, L"Lequ OS Studio", L"Open Theme, Shader Lab & Settings", L"cmd:studio" },
        { SpotlightEntry::Kind::Command, L"Zen Ambient Lock Mode", L"Fullscreen refractive Liquid Glass clock (Win+Alt+Z)", L"cmd:zen" },
        { SpotlightEntry::Kind::Command, L"Toggle Fullscreen Launchpad", L"Open / close Lequ OS Shell (Win+Alt+L)", L"cmd:launchpad" },
        { SpotlightEntry::Kind::Command, L"Optimize for My PC (Benchmark)", L"Measure GPU frame times & lock smoothest tier", L"cmd:bench" },
        { SpotlightEntry::Kind::Command, L"Gaming / Focus Mode", L"Pause animations & minimize GPU load", L"cmd:focus" },
        { SpotlightEntry::Kind::Command, L"Theme: macOS Tahoe Crystal", L"Bright frosted silver-blue liquid glass", L"cmd:theme_tahoe_crystal" },
        { SpotlightEntry::Kind::Command, L"Theme: Aurora Liquid Prism", L"Iridescent cyan & violet prism waves", L"cmd:theme_aurora_prism" },
        { SpotlightEntry::Kind::Command, L"Theme: Midnight Obsidian Glass", L"Apple dark smoked glass with platinum edge", L"cmd:theme_midnight_obsidian" },
        { SpotlightEntry::Kind::Command, L"Theme: Rose Quartz Frost", L"Warm pearl & coral liquid glass", L"cmd:theme_rose_quartz" },
        { SpotlightEntry::Kind::Command, L"Theme: Emerald Mint Glass", L"Deep emerald & sea-glass aurora", L"cmd:theme_emerald_mint" },
        { SpotlightEntry::Kind::Command, L"Restore Original Windows", L"Revert all Windows themes, cursors & taskbar cleanly", L"cmd:restore" },
        { SpotlightEntry::Kind::Command, L"Lock Windows PC", L"Lock workstation immediately", L"cmd:lock" },
        { SpotlightEntry::Kind::Command, L"Sleep PC", L"Put computer into sleep mode", L"cmd:sleep" },
        { SpotlightEntry::Kind::Command, L"Restart PC", L"Reboot Windows cleanly", L"cmd:restart" }
    };
    return cmds;
}

} // namespace

bool SpotlightIndex::TryEvaluateMathOrUnit(const std::wstring& query, std::wstring& outAnswer, std::wstring& outDetail) {
    std::wstring q = ToLower(Trim(query));
    if (q.empty()) return false;

    // 1. Hex conversion: e.g. "255 hex" or "0xff dec"
    if (q.size() > 4 && q.substr(q.size() - 4) == L" hex") {
        wchar_t* end = nullptr;
        long long val = std::wcstoll(q.substr(0, q.size() - 4).c_str(), &end, 10);
        if (end && *end == L'\0') {
            wchar_t buf[64];
            std::swprintf(buf, 64, L"0x%llX", static_cast<unsigned long long>(val));
            outAnswer = buf;
            outDetail = L"Decimal to Hexadecimal";
            return true;
        }
    }

    // 2. Percentage: "50% of 1200"
    size_t ofPos = q.find(L"% of ");
    if (ofPos != std::wstring::npos) {
        double pct = std::wcstod(q.substr(0, ofPos).c_str(), nullptr);
        double base = std::wcstod(q.substr(ofPos + 5).c_str(), nullptr);
        outAnswer = FormatNum(pct * 0.01 * base);
        outDetail = FormatNum(pct) + L"% of " + FormatNum(base);
        return true;
    }

    // 3. Unit conversions: "<val> <from> to <to>"
    size_t toPos = q.find(L" to ");
    if (toPos != std::wstring::npos) {
        std::wstring lhs = Trim(q.substr(0, toPos));
        std::wstring dstUnit = Trim(q.substr(toPos + 4));
        wchar_t* endPtr = nullptr;
        double val = std::wcstod(lhs.c_str(), &endPtr);
        if (endPtr != lhs.c_str()) {
            std::wstring srcUnit = Trim(endPtr);
            auto conv = [&](const wchar_t* a, const wchar_t* b, double res, const wchar_t* desc) {
                if (srcUnit == a && dstUnit == b) {
                    outAnswer = FormatNum(res) + L" " + dstUnit;
                    outDetail = desc;
                    return true;
                }
                return false;
            };
            if (conv(L"km", L"mi", val * 0.621371, L"Kilometers to Miles") ||
                conv(L"mi", L"km", val * 1.609344, L"Miles to Kilometers") ||
                conv(L"c", L"f", val * 9.0 / 5.0 + 32.0, L"Celsius to Fahrenheit") ||
                conv(L"f", L"c", (val - 32.0) * 5.0 / 9.0, L"Fahrenheit to Celsius") ||
                conv(L"kg", L"lb", val * 2.20462, L"Kilograms to Pounds") ||
                conv(L"lb", L"kg", val * 0.453592, L"Pounds to Kilograms") ||
                conv(L"gb", L"mb", val * 1024.0, L"Gigabytes to Megabytes") ||
                conv(L"mb", L"gb", val / 1024.0, L"Megabytes to Gigabytes")) {
                return true;
            }
        }
    }

    // 4. Math expression (must contain an operator or function so bare numbers don't clutter search)
    bool hasOp = (q.find_first_of(L"+-*/^%()") != std::wstring::npos);
    if (!hasOp) return false;

    MathParser mp(q);
    double val = 0.0;
    if (mp.ParseExpr(val) && mp.AtEnd() && std::isfinite(val)) {
        outAnswer = FormatNum(val);
        outDetail = L"= " + Trim(query);
        return true;
    }
    return false;
}

void SpotlightIndex::BuildSync() {
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    std::vector<SpotlightEntry> found;
    std::unordered_set<std::wstring> seen;

    auto addKnownFolder = [&](REFKNOWNFOLDERID id) {
        wchar_t* p = nullptr;
        if (SUCCEEDED(SHGetKnownFolderPath(id, 0, nullptr, &p)) && p) {
            ScanLnkFolder(p, found, seen);
            CoTaskMemFree(p);
        }
    };

    addKnownFolder(FOLDERID_Programs);
    addKnownFolder(FOLDERID_CommonPrograms);
    addKnownFolder(FOLDERID_Desktop);

    // Essential Windows inbox tools
    const std::pair<const wchar_t*, const wchar_t*> basics[] = {
        { L"File Explorer", L"explorer.exe" },
        { L"Task Manager", L"taskmgr.exe" },
        { L"Windows Settings", L"ms-settings:" },
        { L"Command Prompt", L"cmd.exe" },
        { L"Windows PowerShell", L"powershell.exe" },
        { L"Notepad", L"notepad.exe" },
        { L"Calculator", L"calc.exe" },
        { L"Control Panel", L"control.exe" }
    };
    for (const auto& b : basics) {
        if (seen.insert(ToLower(b.first)).second) {
            found.push_back({ SpotlightEntry::Kind::App, b.first, b.second, b.second });
        }
    }

    std::sort(found.begin(), found.end(), [](const SpotlightEntry& a, const SpotlightEntry& b) {
        return a.title < b.title;
    });

    {
        std::lock_guard<std::mutex> lk(mtx_);
        apps_ = std::move(found);
    }
    CoUninitialize();
}

void SpotlightIndex::BuildAsync() {
    std::thread([this]() { BuildSync(); }).detach();
}

void SpotlightIndex::RecordClipboardText(const std::wstring& text) {
    std::wstring trimmed = Trim(text);
    if (trimmed.empty()) return;
    if (trimmed.size() > 512) trimmed.resize(512);
    std::lock_guard<std::mutex> lk(mtx_);
    for (auto it = clipboard_.begin(); it != clipboard_.end(); ++it) {
        if (*it == trimmed) {
            clipboard_.erase(it);
            break;
        }
    }
    clipboard_.push_front(std::move(trimmed));
    while (clipboard_.size() > 20) clipboard_.pop_back();
}

std::vector<std::wstring> SpotlightIndex::GetClipboardHistory() const {
    std::lock_guard<std::mutex> lk(mtx_);
    return { clipboard_.begin(), clipboard_.end() };
}

std::vector<SpotlightEntry> SpotlightIndex::GetAllApps(size_t maxCount) const {
    std::lock_guard<std::mutex> lk(mtx_);
    size_t n = std::min(maxCount, apps_.size());
    return { apps_.begin(), apps_.begin() + n };
}

std::vector<SpotlightEntry> SpotlightIndex::Query(const std::wstring& input, size_t maxResults) const {
    std::vector<SpotlightEntry> out;
    std::wstring q = ToLower(Trim(input));

    std::wstring ans, detail;
    if (TryEvaluateMathOrUnit(input, ans, detail)) {
        out.push_back({ SpotlightEntry::Kind::MathResult, ans, detail, L"copy:" + ans });
    }

    const auto& cmds = BuiltinCommands();
    if (q.empty()) {
        for (size_t i = 0; i < std::min<size_t>(maxResults, cmds.size()); ++i) {
            out.push_back(cmds[i]);
        }
        return out;
    }

    for (const auto& c : cmds) {
        if (ToLower(c.title).find(q) != std::wstring::npos || ToLower(c.subtitle).find(q) != std::wstring::npos) {
            out.push_back(c);
            if (out.size() >= maxResults) return out;
        }
    }

    std::lock_guard<std::mutex> lk(mtx_);
    // Prefix matches first, then substring matches
    for (const auto& app : apps_) {
        if (ToLower(app.title).rfind(q, 0) == 0) {
            out.push_back(app);
            if (out.size() >= maxResults) return out;
        }
    }
    for (const auto& app : apps_) {
        std::wstring low = ToLower(app.title);
        if (low.rfind(q, 0) != 0 && low.find(q) != std::wstring::npos) {
            out.push_back(app);
            if (out.size() >= maxResults) return out;
        }
    }
    return out;
}

} // namespace lequ
