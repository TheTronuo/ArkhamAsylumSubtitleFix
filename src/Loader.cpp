#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <unknwn.h>
#include <string>
#include <vector>

// Minimal proxy. Loads ArkhamSubtitleScale.asi next to the game executable.
namespace {
using DirectInput8CreateFn = HRESULT (WINAPI*)(HINSTANCE,DWORD,REFIID,LPVOID*,LPUNKNOWN);
INIT_ONCE g_once = INIT_ONCE_STATIC_INIT;
HMODULE g_original = nullptr;
DirectInput8CreateFn g_originalCreate = nullptr;

std::wstring GetDynamicModulePath(HMODULE mod) {
    std::vector<wchar_t> buffer(MAX_PATH);
    while(buffer.size() <= 32768) {
        DWORD n = GetModuleFileNameW(mod, buffer.data(), (DWORD)buffer.size());
        if(n == 0) return {};
        if(n < buffer.size() - 1) return std::wstring(buffer.data(), n);
        buffer.resize(buffer.size() * 2);
    }
    return {};
}

std::wstring GetSystemDllPath(const wchar_t* dllName) {
    UINT needed = GetSystemDirectoryW(nullptr, 0);
    if(!needed) return {};
    std::vector<wchar_t> buffer(needed + 1);
    UINT n = GetSystemDirectoryW(buffer.data(), (DWORD)buffer.size());
    if(!n || n >= buffer.size()) return {};
    std::wstring dir(buffer.data(), n);
    if(!dir.empty() && dir.back() != L'\\') dir.push_back(L'\\');
    dir += dllName;
    return dir;
}

BOOL CALLBACK Initialize(PINIT_ONCE, PVOID, PVOID*) {
    std::wstring sysDll = GetSystemDllPath(L"dinput8.dll");
    if(!sysDll.empty()) {
        g_original = LoadLibraryW(sysDll.c_str());
        if(g_original)
            g_originalCreate = (DirectInput8CreateFn)GetProcAddress(g_original, "DirectInput8Create");
    }
    std::wstring exePath = GetDynamicModulePath(nullptr);
    size_t slash = exePath.find_last_of(L"\\/");
    if(slash == std::wstring::npos) return TRUE;
    std::wstring asiPath = exePath.substr(0, slash + 1) + L"ArkhamSubtitleScale.asi";
    HMODULE plugin = LoadLibraryW(asiPath.c_str());
    if(plugin) {
        auto init = (BOOL (__cdecl*)())GetProcAddress(plugin, "InitializeSubtitleScale");
        if(init) init();
    } else {
        OutputDebugStringW(L"Arkham Subtitle Scale: ASI could not be loaded.\n");
    }
    return TRUE;
}
} // namespace

extern "C" HRESULT WINAPI ProxyDirectInput8Create(HINSTANCE instance,DWORD version,REFIID iid,LPVOID* out,LPUNKNOWN outer) {
    InitOnceExecuteOnce(&g_once, Initialize, nullptr, nullptr);
    if(!g_originalCreate) {
        if(out) *out = nullptr;
        return E_FAIL;
    }
    return g_originalCreate(instance, version, iid, out, outer);
}

BOOL WINAPI DllMain(HINSTANCE instance,DWORD reason,LPVOID) {
    if(reason == DLL_PROCESS_ATTACH) DisableThreadLibraryCalls(instance);
    return TRUE;
}
