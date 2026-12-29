#include "BootPersistence.hpp"
#include "ThemeBackup.hpp"
#include <windows.h>
#include <shellapi.h>
#include <taskschd.h>
#include <oleauto.h>
#include <filesystem>

namespace fs = std::filesystem;

namespace lequ {

namespace {
class BstrGuard {
    BSTR b_ = nullptr;
public:
    explicit BstrGuard(const wchar_t* s) { b_ = s ? SysAllocString(s) : nullptr; }
    ~BstrGuard() { if (b_) SysFreeString(b_); }
    BSTR get() const { return b_; }
    BstrGuard(const BstrGuard&) = delete;
    BstrGuard& operator=(const BstrGuard&) = delete;
};

VARIANT EmptyVar() {
    VARIANT v;
    VariantInit(&v);
    return v;
}

bool RegisterLogonTaskCom(const std::wstring& exePath, bool create) {
    HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    bool didInit = SUCCEEDED(hr);

    ITaskService* service = nullptr;
    hr = CoCreateInstance(CLSID_TaskScheduler, nullptr, CLSCTX_INPROC_SERVER, IID_ITaskService,
                          reinterpret_cast<void**>(&service));
    if (FAILED(hr) || !service) {
        if (didInit) CoUninitialize();
        return false;
    }

    VARIANT empty = EmptyVar();
    hr = service->Connect(empty, empty, empty, empty);
    ITaskFolder* root = nullptr;
    if (SUCCEEDED(hr)) {
        BstrGuard rootPath(L"\\");
        hr = service->GetFolder(rootPath.get(), &root);
    }

    bool ok = false;
    if (SUCCEEDED(hr) && root) {
        BstrGuard taskName(L"LequOS_InstantBoot");
        if (!create) {
            HRESULT dr = root->DeleteTask(taskName.get(), 0);
            ok = SUCCEEDED(dr) || dr == HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND);
        } else {
            ITaskDefinition* def = nullptr;
            if (SUCCEEDED(service->NewTask(0, &def)) && def) {
                ITaskSettings* settings = nullptr;
                if (SUCCEEDED(def->get_Settings(&settings)) && settings) {
                    settings->put_DisallowStartIfOnBatteries(VARIANT_FALSE);
                    settings->put_StopIfGoingOnBatteries(VARIANT_FALSE);
                    BstrGuard pt0s(L"PT0S");
                    settings->put_ExecutionTimeLimit(pt0s.get());
                    settings->put_Priority(4); // Above normal startup scheduling
                    settings->put_AllowDemandStart(VARIANT_TRUE);
                    settings->Release();
                }

                ITriggerCollection* triggers = nullptr;
                if (SUCCEEDED(def->get_Triggers(&triggers)) && triggers) {
                    ITrigger* trig = nullptr;
                    if (SUCCEEDED(triggers->Create(TASK_TRIGGER_LOGON, &trig)) && trig) {
                        ILogonTrigger* logon = nullptr;
                        if (SUCCEEDED(trig->QueryInterface(IID_ILogonTrigger, reinterpret_cast<void**>(&logon))) && logon) {
                            BstrGuard tid(L"LequOSLogon");
                            logon->put_Id(tid.get());
                            logon->Release();
                        }
                        trig->Release();
                    }
                    triggers->Release();
                }

                IActionCollection* actions = nullptr;
                if (SUCCEEDED(def->get_Actions(&actions)) && actions) {
                    IAction* act = nullptr;
                    if (SUCCEEDED(actions->Create(TASK_ACTION_EXEC, &act)) && act) {
                        IExecAction* exec = nullptr;
                        if (SUCCEEDED(act->QueryInterface(IID_IExecAction, reinterpret_cast<void**>(&exec))) && exec) {
                            BstrGuard pathB(exePath.c_str());
                            BstrGuard argsB(L"--autostart");
                            exec->put_Path(pathB.get());
                            exec->put_Arguments(argsB.get());
                            exec->Release();
                        }
                        act->Release();
                    }
                    actions->Release();
                }

                IRegisteredTask* regTask = nullptr;
                VARIANT sddl = EmptyVar();
                hr = root->RegisterTaskDefinition(taskName.get(), def, TASK_CREATE_OR_UPDATE,
                                                  empty, empty, TASK_LOGON_INTERACTIVE_TOKEN, sddl, &regTask);
                ok = SUCCEEDED(hr);
                if (regTask) regTask->Release();
                def->Release();
            }
        }
        root->Release();
    }

    service->Release();
    if (didInit) CoUninitialize();
    return ok;
}
} // namespace

bool BootPersistence::IsProcessElevated() {
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) return false;
    TOKEN_ELEVATION elev{};
    DWORD size = sizeof(elev);
    bool elevated = GetTokenInformation(token, TokenElevation, &elev, size, &size) && elev.TokenIsElevated != 0;
    CloseHandle(token);
    return elevated;
}

std::wstring BootPersistence::InstalledUserExePath() {
    return GetLequDataDir() + L"\\LequOS.exe";
}

std::wstring BootPersistence::InstalledSystemExePath() {
    return GetLequProgramDataDir() + L"\\LequOS.exe";
}

bool BootPersistence::EnsureInstalledInUserData() {
    const std::wstring src = GetExePath();
    const std::wstring dst = InstalledUserExePath();
    std::error_code ec;
    if (fs::exists(dst, ec) && fs::equivalent(src, dst, ec)) return true;
    EnsureDirectoryExists(GetLequDataDir());
    return CopyFileW(src.c_str(), dst.c_str(), FALSE) != 0;
}

bool BootPersistence::SetAutoStartEnabled(bool enabled) {
    EnsureInstalledInUserData();
    const std::wstring exe = InstalledUserExePath();
    bool taskOk = RegisterLogonTaskCom(exe, enabled);

    HKEY hKey = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Run",
                        0, nullptr, 0, KEY_SET_VALUE, nullptr, &hKey, nullptr) == ERROR_SUCCESS) {
        if (enabled) {
            std::wstring cmd = L"\"" + exe + L"\" --autostart";
            RegSetValueExW(hKey, L"LequOS", 0, REG_SZ,
                           reinterpret_cast<const BYTE*>(cmd.c_str()),
                           static_cast<DWORD>((cmd.size() + 1) * sizeof(wchar_t)));
        } else {
            RegDeleteValueW(hKey, L"LequOS");
        }
        RegCloseKey(hKey);
    }
    return taskOk;
}

bool BootPersistence::IsZeroFlashShellEnabled() {
    DWORD type = 0, size = 0;
    const wchar_t* key = L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\Winlogon";
    if (RegGetValueW(HKEY_LOCAL_MACHINE, key, L"Userinit", RRF_RT_REG_SZ, &type, nullptr, &size) != ERROR_SUCCESS || size == 0) {
        return false;
    }
    std::wstring buf(size / sizeof(wchar_t), L'\0');
    if (RegGetValueW(HKEY_LOCAL_MACHINE, key, L"Userinit", RRF_RT_REG_SZ, &type, buf.data(), &size) != ERROR_SUCCESS) {
        return false;
    }
    return buf.find(L"LequOS.exe") != std::wstring::npos;
}

bool BootPersistence::ApplyWinlogonShellDirect(bool enable) {
    if (!IsProcessElevated()) return false;
    const wchar_t* key = L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\Winlogon";
    wchar_t sysDirBuf[MAX_PATH]{};
    GetSystemDirectoryW(sysDirBuf, MAX_PATH);
    const std::wstring defaultUserinit = std::wstring(sysDirBuf) + L"\\userinit.exe,";

    if (enable) {
        const std::wstring sysDir = GetLequProgramDataDir();
        EnsureDirectoryExists(sysDir);
        const std::wstring src = GetExePath();
        const std::wstring dst = InstalledSystemExePath();
        std::error_code ec;
        if (!fs::exists(dst, ec) || !fs::equivalent(src, dst, ec)) {
            if (!CopyFileW(src.c_str(), dst.c_str(), FALSE)) return false;
        }
        if (!fs::exists(dst, ec)) return false;

        // Keep Shell=explorer.exe untouched so Explorer always launches full Desktop/Taskbar/Start!
        // Place LequOS --userinit BEFORE userinit.exe so the curtain renders before Explorer draws a single pixel.
        std::wstring val = L"\"" + dst + L"\" --userinit," + defaultUserinit;
        HKEY hKey = nullptr;
        if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, key, 0, KEY_SET_VALUE, &hKey) != ERROR_SUCCESS) return false;
        LONG r = RegSetValueExW(hKey, L"Userinit", 0, REG_SZ,
                                reinterpret_cast<const BYTE*>(val.c_str()),
                                static_cast<DWORD>((val.size() + 1) * sizeof(wchar_t)));
        RegCloseKey(hKey);
        return r == ERROR_SUCCESS;
    } else {
        HKEY hKey = nullptr;
        if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, key, 0, KEY_SET_VALUE, &hKey) != ERROR_SUCCESS) return false;
        LONG r = RegSetValueExW(hKey, L"Userinit", 0, REG_SZ,
                                reinterpret_cast<const BYTE*>(defaultUserinit.c_str()),
                                static_cast<DWORD>((defaultUserinit.size() + 1) * sizeof(wchar_t)));
        // Also ensure Shell was never left non-default from any earlier version
        const std::wstring defShell = L"explorer.exe";
        RegSetValueExW(hKey, L"Shell", 0, REG_SZ,
                       reinterpret_cast<const BYTE*>(defShell.c_str()),
                       static_cast<DWORD>((defShell.size() + 1) * sizeof(wchar_t)));
        RegCloseKey(hKey);
        return r == ERROR_SUCCESS;
    }
}

int BootPersistence::RunUserinitShim() {
    if (IsShiftEmergencyBypassHeld()) return 0;

    HANDLE evt = CreateEventW(nullptr, TRUE, FALSE, L"Local\\LequOS_CurtainVisible");
    std::wstring exe = GetExePath();
    std::wstring cmd = L"\"" + exe + L"\" --shell-boot";

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    if (CreateProcessW(exe.c_str(), cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) {
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        // Wait max 450ms for curtain window to be painted before Winlogon continues to userinit.exe
        if (evt) WaitForSingleObject(evt, 450);
    }
    if (evt) CloseHandle(evt);
    return 0;
}

void BootPersistence::SignalCurtainVisible() {
    if (HANDLE evt = OpenEventW(EVENT_MODIFY_STATE, FALSE, L"Local\\LequOS_CurtainVisible")) {
        SetEvent(evt);
        CloseHandle(evt);
    }
}

bool BootPersistence::EnableZeroFlashShell(bool enable, bool allowUacPrompt) {
    if (IsProcessElevated()) {
        return ApplyWinlogonShellDirect(enable);
    }
    if (!allowUacPrompt) return false;

    const std::wstring exe = GetExePath();
    const wchar_t* arg = enable ? L"--enable-zero-flash" : L"--disable-zero-flash";
    SHELLEXECUTEINFOW sei{};
    sei.cbSize = sizeof(sei);
    sei.fMask = SEE_MASK_NOCLOSEPROCESS;
    sei.lpVerb = L"runas";
    sei.lpFile = exe.c_str();
    sei.lpParameters = arg;
    sei.nShow = SW_HIDE;
    if (!ShellExecuteExW(&sei)) return false;
    if (sei.hProcess) {
        WaitForSingleObject(sei.hProcess, 15000);
        DWORD code = 1;
        GetExitCodeProcess(sei.hProcess, &code);
        CloseHandle(sei.hProcess);
        return code == 0;
    }
    return false;
}

bool BootPersistence::IsShiftEmergencyBypassHeld() {
    return (GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0;
}

bool BootPersistence::SpawnExplorerBehindCurtain() {
    // Only spawn if desktop shell isn't already alive
    if (FindWindowW(L"Shell_TrayWnd", nullptr) != nullptr) return true;
    wchar_t winDir[MAX_PATH]{};
    GetWindowsDirectoryW(winDir, MAX_PATH);
    std::wstring expPath = std::wstring(winDir) + L"\\explorer.exe";

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_SHOWMINNOACTIVE;
    PROCESS_INFORMATION pi{};
    if (CreateProcessW(expPath.c_str(), nullptr, nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) {
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        return true;
    }
    return false;
}

bool BootPersistence::WaitForExplorerReady(unsigned long timeoutMs) {
    ULONGLONG start = GetTickCount64();
    while (GetTickCount64() - start < timeoutMs) {
        if (FindWindowW(L"Shell_TrayWnd", nullptr) && FindWindowW(L"Progman", nullptr)) {
            return true;
        }
        Sleep(40);
    }
    return FindWindowW(L"Progman", nullptr) != nullptr;
}

} // namespace lequ
