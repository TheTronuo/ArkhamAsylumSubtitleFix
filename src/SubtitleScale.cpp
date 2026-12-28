#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <cstdlib>
#include <cstdint>
#include <clocale>
#include <string>
#include <vector>
#include "NativeFont.h"
#include "Sha256.h"
#include "Version.h"

static float g_scale = 2.0f;
static float g_verticalOffset = 0.0f;
static float g_cutsceneVerticalOffset = 0.0f;
static int g_steps[2] = {36,52};
static int g_stepDelta = 16;
using MeasureFn = void (__cdecl*)(void*,int*,int*,const wchar_t*,...);
using DrawFn = void (__cdecl*)(void*,float,float,const wchar_t*,void*,const void*,float,float,float,const void*);
static MeasureFn g_measure;
static DrawFn g_draw;
static std::wstring g_logPath;
static LONG g_drawLogged;

static void Log(const char* message) {
    if(g_logPath.empty()) return;
    HANDLE f=CreateFileW(g_logPath.c_str(),FILE_APPEND_DATA,FILE_SHARE_READ,nullptr,OPEN_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
    if(f!=INVALID_HANDLE_VALUE) { DWORD n; WriteFile(f,message,(DWORD)strlen(message),&n,nullptr); CloseHandle(f); }
}

static std::wstring GetDynamicModulePath(HMODULE mod) {
    std::vector<wchar_t> buffer(MAX_PATH);
    while(buffer.size()<=32768) {
        DWORD n=GetModuleFileNameW(mod,buffer.data(),(DWORD)buffer.size());
        if(n==0) return {};
        if(n<buffer.size()-1) return std::wstring(buffer.data(),n);
        buffer.resize(buffer.size()*2);
    }
    return {};
}

static void DrawScaledWithOffset(void* canvas,float center,float y,const wchar_t* text,void* font,const void* color,float offset) {
    if(!canvas || !font || !text) return;
    int width=0,height=0;
    // Preserve the original wrapper's varargs measurement ABI.
    g_measure(font,&width,&height,text);
    NativeFontDrawScope nativeFontDraw;
    g_draw(canvas,center-width*g_scale*0.5f,y+offset,text,font,color,g_scale,g_scale,0.0f,nullptr);
    if(InterlockedCompareExchange(&g_drawLogged,1,0)==0) Log("Subtitle drawing hook reached.\r\n");
}
static void __cdecl DrawScaled(void* canvas,float center,float y,const wchar_t* text,void* font,const void* color) {
    DrawScaledWithOffset(canvas,center,y,text,font,color,g_verticalOffset);
}
static void __cdecl DrawCutsceneScaled(void* canvas,float center,float y,const wchar_t* text,void* font,const void* color) {
    DrawScaledWithOffset(canvas,center,y,text,font,color,g_cutsceneVerticalOffset);
}

struct SubtitleSettings {
    bool enabled = true;
    bool nativeFont = true;
    bool allowUnlistedExe = false;
    float scale = 2.0f;
    float verticalOffset = 0.0f;
    float cutsceneVerticalOffset = 0.0f;
};

static std::wstring TrimIniValue(const wchar_t* raw) {
    std::wstring s(raw ? raw : L"");
    size_t comment = s.find(L';');
    if(comment != std::wstring::npos) s.erase(comment);
    const wchar_t* ws = L" \t\r\n";
    size_t first = s.find_first_not_of(ws);
    if(first == std::wstring::npos) return {};
    size_t last = s.find_last_not_of(ws);
    return s.substr(first, last - first + 1);
}

static bool ParseDoubleInvariant(const std::wstring& s, double& out) {
    if(s.empty()) return false;
    static _locale_t cLocale = _create_locale(LC_NUMERIC, "C");
    wchar_t* end = nullptr;
    double parsed = cLocale ? _wcstod_l(s.c_str(), &end, cLocale) : wcstod(s.c_str(), &end);
    if(end == s.c_str() || *end != L'\0' || !std::isfinite(parsed)) return false;
    out = parsed;
    return true;
}

static bool ParseBoolSetting(const wchar_t* ini, const wchar_t* key, bool defaultValue, bool& out) {
    wchar_t raw[128];
    GetPrivateProfileStringW(L"Subtitles", key, defaultValue ? L"1" : L"0", raw, 128, ini);
    std::wstring trimmed = TrimIniValue(raw);
    if(trimmed.empty()) { out = defaultValue; return true; }
    wchar_t* end = nullptr;
    long v = wcstol(trimmed.c_str(), &end, 10);
    if(end == trimmed.c_str() || *end != L'\0' || (v != 0 && v != 1)) return false;
    out = (v != 0);
    return true;
}

static bool ReadVerticalOffsets(const wchar_t* ini, float& outVertical, float& outCutscene) {
    wchar_t rawVertical[128], rawCutscene[128];
    GetPrivateProfileStringW(L"Subtitles", L"VerticalOffset", L"0", rawVertical, 128, ini);
    std::wstring verticalStr = TrimIniValue(rawVertical);
    double parsed = 0.0;
    if(!ParseDoubleInvariant(verticalStr, parsed) || parsed < -1000.0 || parsed > 1000.0) {
        Log("Invalid VerticalOffset; use -1000 to 1000 pixels. No hooks installed.\r\n");
        return false;
    }
    // Existing INIs keep their previous video subtitle position when CutsceneVerticalOffset is absent.
    GetPrivateProfileStringW(L"Subtitles", L"CutsceneVerticalOffset", verticalStr.c_str(), rawCutscene, 128, ini);
    std::wstring cutsceneStr = TrimIniValue(rawCutscene);
    double cutsceneParsed = 0.0;
    if(!ParseDoubleInvariant(cutsceneStr, cutsceneParsed) || cutsceneParsed < -1000.0 || cutsceneParsed > 1000.0) {
        Log("Invalid CutsceneVerticalOffset; use -1000 to 1000 pixels. No hooks installed.\r\n");
        return false;
    }
    outVertical = (float)parsed;
    outCutscene = (float)cutsceneParsed;
    return true;
}

#ifdef SUBTITLE_TEST
static bool ReadVerticalOffsets(const wchar_t* ini) {
    return ReadVerticalOffsets(ini, g_verticalOffset, g_cutsceneVerticalOffset);
}
#endif

static bool ReadSettings(const wchar_t* ini, SubtitleSettings& out) {
    SubtitleSettings candidate{};
    if(!ParseBoolSetting(ini, L"Enabled", true, candidate.enabled)) {
        Log("Invalid Enabled; use 0 or 1. No hooks installed.\r\n");
        return false;
    }
    if(!candidate.enabled) {
        out = candidate;
        return true;
    }
    if(!ParseBoolSetting(ini, L"NativeFont", true, candidate.nativeFont)) {
        Log("Invalid NativeFont; use 0 or 1. No hooks installed.\r\n");
        return false;
    }
    if(!ParseBoolSetting(ini, L"AllowUnlistedExe", false, candidate.allowUnlistedExe)) {
        Log("Invalid AllowUnlistedExe; use 0 or 1. No hooks installed.\r\n");
        return false;
    }
    wchar_t rawScale[128];
    GetPrivateProfileStringW(L"Subtitles", L"Scale", L"2.0", rawScale, 128, ini);
    double parsedScale = 0.0;
    if(!ParseDoubleInvariant(TrimIniValue(rawScale), parsedScale) || parsedScale < 0.5 || parsedScale > 4.0) {
        Log("Invalid Scale; use 0.5 to 4.0 with a decimal point. No hooks installed.\r\n");
        return false;
    }
    candidate.scale = (float)parsedScale;
    if(!ReadVerticalOffsets(ini, candidate.verticalOffset, candidate.cutsceneVerticalOffset))
        return false;
    out = candidate;
    return true;
}

// LEA replacements preserve flags and every register except the destination,
// using linear arithmetic rather than indexed memory lookup (no OOB possible).
static __declspec(naked) void StepEax() {
    __asm {
        pushfd
        imul eax,dword ptr [g_stepDelta]
        add eax,dword ptr [g_steps]
        popfd
        ret
    }
}
static __declspec(naked) void StepEcx() {
    __asm {
        pushfd
        imul ecx,dword ptr [g_stepDelta]
        add ecx,dword ptr [g_steps]
        popfd
        ret
    }
}

struct Patch { BYTE* at; BYTE before[8]; BYTE after[8]; SIZE_T size; };
static constexpr unsigned kPatchCount=13;
static void CallBytes(BYTE* out,BYTE* at,const void* target) {
    out[0]=0xe8;
    uint32_t relative=(uint32_t)((uintptr_t)target-(uintptr_t)(at+5));
    memcpy(out+1,&relative,4);
}
static void MakePatches(BYTE* base,Patch (&p)[kPatchCount]) {
    constexpr uint32_t draws[]={0x9458d7,0x945913,0x94594f,0x94598b,0x9459c0,
                               0x956212,0x95624e,0x95628a,0x9562c6,0x9562fb};
    for(unsigned i=0;i<10;i++) {
        p[i].at=base+draws[i]; p[i].size=5;
        CallBytes(p[i].before,p[i].at,base+0x6b00a0);
        // First five calls are gameplay; last five are video text and shadows.
        CallBytes(p[i].after,p[i].at,i<5?DrawScaled:DrawCutsceneScaled);
    }
    // One load supplies both confirmed layout ScaleX/ScaleY fields.
    p[10].at=base+0x955ea5; p[10].size=8;
    const BYTE load[]={0xf3,0x0f,0x10,0x0d,0,0,0,0};
    memcpy(p[10].before,load,8); memcpy(p[10].after,load,8);
    uint32_t original=(uint32_t)(uintptr_t)(base+0x1a3f35c);
    uint32_t replacement=(uint32_t)(uintptr_t)&g_scale;
    memcpy(p[10].before+4,&original,4); memcpy(p[10].after+4,&replacement,4);
    const BYTE a[]={0x8d,0x04,0xc5,0x12,0,0,0}, c[]={0x8d,0x0c,0xcd,0x12,0,0,0};
    p[11].at=base+0x945891; p[11].size=7;
    p[12].at=base+0x95614e; p[12].size=7;
    memcpy(p[11].before,a,7); memcpy(p[12].before,c,7);
    CallBytes(p[11].after,p[11].at,StepEax); CallBytes(p[12].after,p[12].at,StepEcx);
    p[11].after[5]=p[11].after[6]=p[12].after[5]=p[12].after[6]=0x90;
}
static bool ApplyPatches(Patch (&p)[kPatchCount]) {
    // Refuse conflicting bytes before making any change.
    for(const auto& site:p) if(memcmp(site.at,site.before,site.size)) return false;
    DWORD old[kPatchCount]={}; unsigned n=0;
    for(;n<kPatchCount;n++) if(!VirtualProtect(p[n].at,p[n].size,PAGE_EXECUTE_READWRITE,&old[n])) break;
    if(n!=kPatchCount) {
        while(n) { --n; DWORD ignored; VirtualProtect(p[n].at,p[n].size,old[n],&ignored); }
        return false;
    }
    for(const auto& site:p) memcpy(site.at,site.after,site.size);
    FlushInstructionCache(GetCurrentProcess(),nullptr,0);
    // Sites share pages; reverse restore recovers their original protection.
    for(unsigned i=kPatchCount;i-->0;) { DWORD ignored; VirtualProtect(p[i].at,p[i].size,old[i],&ignored); }
    return true;
}

static bool ReadableCodeRange(const BYTE* address, size_t length) {
    MEMORY_BASIC_INFORMATION mbi{};
    if(!VirtualQuery(address, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT) return false;
    if(mbi.Protect & (PAGE_GUARD | PAGE_NOACCESS)) return false;
    if(!(mbi.Protect & (PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY | PAGE_READONLY | PAGE_READWRITE))) return false;
    size_t offset = (size_t)(address - static_cast<const BYTE*>(mbi.BaseAddress));
    return mbi.RegionSize >= offset + length;
}

static bool VerifyGameCodeSignatures(BYTE* base) {
    if(!base || !ReadableCodeRange(base, 4096)) return false;
    auto dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    if(dos->e_magic != IMAGE_DOS_SIGNATURE || dos->e_lfanew < 0 || dos->e_lfanew > (LONG)(4096 - sizeof(IMAGE_NT_HEADERS32)))
        return false;
    auto nt = reinterpret_cast<const IMAGE_NT_HEADERS32*>(base + dos->e_lfanew);
    if(nt->Signature != IMAGE_NT_SIGNATURE ||
       nt->FileHeader.Machine != IMAGE_FILE_MACHINE_I386 ||
       nt->OptionalHeader.SizeOfImage != 40579072)
        return false;
    // ASLR-invariant function prologues for MeasureText (0x6584b0), DrawText (0x6a7ed0), and SubtitleWrapper (0x6b00a0).
    static constexpr BYTE expectedMeasure[10] = {0xb8,0x48,0x20,0x00,0x00,0xe8,0x86,0xf4,0xfd,0x00};
    static constexpr BYTE expectedDraw[16]    = {0x55,0x8b,0xec,0x83,0xe4,0xf0,0x81,0xec,0xd4,0x00,0x00,0x00,0x53,0x8b,0x5d,0x18};
    static constexpr BYTE expectedWrapper[14] = {0x83,0xec,0x08,0x56,0x8b,0x74,0x24,0x1c,0x57,0x8b,0x7c,0x24,0x24,0x56};
    if(!ReadableCodeRange(base + 0x6584b0, sizeof(expectedMeasure)) || memcmp(base + 0x6584b0, expectedMeasure, sizeof(expectedMeasure)) != 0)
        return false;
    if(!ReadableCodeRange(base + 0x6a7ed0, sizeof(expectedDraw)) || memcmp(base + 0x6a7ed0, expectedDraw, sizeof(expectedDraw)) != 0)
        return false;
    if(!ReadableCodeRange(base + 0x6b00a0, sizeof(expectedWrapper)) || memcmp(base + 0x6b00a0, expectedWrapper, sizeof(expectedWrapper)) != 0)
        return false;
    return true;
}

static bool ComputeFileSha256(const wchar_t* path, unsigned char outDigest[32]) {
    HANDLE f=CreateFileW(path,GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
    if(f==INVALID_HANDLE_VALUE) return false;
    Sha256Context ctx;
    std::vector<unsigned char> buffer(262144);
    DWORD n=0;
    bool ok=true;
    while(true) {
        if(!ReadFile(f,buffer.data(),(DWORD)buffer.size(),&n,nullptr)) { ok=false; break; }
        if(!n) break;
        ctx.Update(buffer.data(),n);
    }
    CloseHandle(f);
    if(!ok) return false;
    ctx.Final(outDigest);
    return true;
}

static bool SupportedExe(const wchar_t* path, char outHex[65] = nullptr) {
    if(outHex) outHex[0] = '\0';
    // Exact inspected builds. Their 13 subtitle hook sites, target prologues and LZO decoder are identical.
    static constexpr unsigned char expected[][32]={
        // Original Steam GOTY.
        {0x4d,0xac,0x1f,0x5e,0x2a,0xc6,0x71,0x0b,0x73,0x78,0xfd,0xce,0x74,0x60,0x1f,0x61,
         0x6f,0x47,0x53,0xe3,0x75,0x6c,0xb5,0xfd,0xa6,0x3c,0x75,0x19,0xcc,0x2e,0xb0,0x28},
        // Steam GOTY with the two-byte Joker DLC patch (issue #6).
        {0xed,0x65,0xce,0x3c,0x52,0xba,0xca,0x7a,0xda,0xea,0x00,0xcb,0x0e,0x5d,0xef,0x3d,
         0x8a,0x78,0xbd,0x05,0xf7,0xce,0xac,0xd6,0x8a,0x68,0x46,0x2e,0x92,0xd8,0xda,0xb2},
        // Supplied GOG build, without the Joker DLC patch.
        {0x94,0x83,0xc5,0x08,0x4c,0x7e,0xf0,0x2d,0x72,0x43,0x61,0x6d,0xbc,0x31,0x21,0x93,
         0x63,0x65,0x2f,0xc7,0x3b,0xb2,0x9a,0x15,0x5a,0x99,0x40,0xf5,0xcb,0x1c,0xc6,0xcd},
        // Same supplied GOG build with the two-byte Joker DLC patch.
        {0x6d,0x10,0x55,0xfb,0xd9,0xb9,0x47,0xd6,0xa1,0x73,0x71,0x1b,0xbd,0x73,0x7a,0x11,
         0xb9,0x70,0x76,0xfd,0xaf,0x3b,0x0c,0x7c,0xb6,0xae,0xba,0xd0,0x05,0xd7,0xf5,0xe6}
    };
    unsigned char actual[32];
    if(!ComputeFileSha256(path, actual)) return false;
    if(outHex) Sha256Hex(actual, outHex);
    for(const auto& candidate:expected)
        if(!memcmp(actual,candidate,32)) return true;
    return false;
}

#ifndef SUBTITLE_TEST
extern "C" __declspec(dllexport) BOOL __cdecl InitializeSubtitleScale() {
    static LONG once=0;
    if(InterlockedCompareExchange(&once,1,0)) return TRUE;
    std::wstring exe = GetDynamicModulePath(nullptr);
    size_t binarySlash = exe.find_last_of(L"\\/");
    if(binarySlash == std::wstring::npos) return FALSE;
    std::wstring binDir = exe.substr(0, binarySlash);
    std::wstring ini = binDir + L"\\ArkhamSubtitleScale.ini";
    g_logPath = binDir + L"\\ArkhamSubtitleScale.log";

    HANDLE log=CreateFileW(g_logPath.c_str(),GENERIC_WRITE,FILE_SHARE_READ,nullptr,CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
    if(log!=INVALID_HANDLE_VALUE) CloseHandle(log);
    Log("Arkham Subtitle Scale " ARKHAM_VERSION_STR " (x86), original native font contours; Direct3D9 Reset recovery.\r\n");
    // Stable builds retain normal status/error logging without prerelease diagnostics.
    SetNativeFontDiagnostics(false);

    SubtitleSettings settings{};
    if(!ReadSettings(ini.c_str(), settings)) return FALSE;
    if(!settings.enabled) { Log("Disabled; no hooks installed.\r\n"); return TRUE; }
    g_scale = settings.scale;
    g_verticalOffset = settings.verticalOffset;
    g_cutsceneVerticalOffset = settings.cutsceneVerticalOffset;
    g_steps[0] = (int)std::lround(18.0f * g_scale);
    g_steps[1] = (int)std::lround(26.0f * g_scale);
    g_stepDelta = g_steps[1] - g_steps[0];

    char exeHash[65] = {};
    if(!SupportedExe(exe.c_str(), exeHash)) {
        if(!settings.allowUnlistedExe) {
            char msg[240];
            sprintf_s(msg, "Unsupported EXE SHA256 (%s); no hooks installed. Set AllowUnlistedExe=1 only for compatible patched builds.\r\n",
                      exeHash[0] ? exeHash : "unreadable");
            Log(msg);
            return FALSE;
        }
        char msg[220];
        sprintf_s(msg, "Unlisted EXE SHA256 (%s); AllowUnlistedExe=1 enabled, verifying in-memory code signatures.\r\n",
                  exeHash[0] ? exeHash : "unreadable");
        Log(msg);
    }

    BYTE* base = (BYTE*)GetModuleHandleW(nullptr);
    if(!VerifyGameCodeSignatures(base)) {
        Log("Unexpected PE layout or target function signatures; no hooks installed.\r\n");
        return FALSE;
    }

    size_t rootSlash = binDir.find_last_of(L"\\/");
    if(rootSlash == std::wstring::npos) return FALSE;
    std::wstring gameRoot = binDir.substr(0, rootSlash);

    if(settings.nativeFont) {
        if(!InitializeNativeFontDecoder(base,Log) || !PrepareNativeFonts(gameRoot.c_str(),Log) || !InstallNativeFontHooks(Log))
            Log("Native fonts unavailable. Falling back to the original bitmap scaling, with the same layout and offsets.\r\n");
    } else {
        Log("NativeFont=0. Using the original bitmap scaling.\r\n");
    }

    g_measure=(MeasureFn)(base+0x6584b0); g_draw=(DrawFn)(base+0x6a7ed0);
    Patch patches[kPatchCount]={}; MakePatches(base,patches);
    if(!ApplyPatches(patches)) { Log("Hook validation/protection failed; no hooks installed.\r\n"); return FALSE; }
    char message[224];
    sprintf_s(message,"Installed 13 hooks. Scale=%.3f; VerticalOffset=%.1f px; CutsceneVerticalOffset=%.1f px; line steps=%d/%d.\r\n",
              g_scale,g_verticalOffset,g_cutsceneVerticalOffset,g_steps[0],g_steps[1]);
    Log(message); return TRUE;
}

// Standard Ultimate ASI Loader entry point for compatibility alongside other dinput8.dll loaders.
extern "C" __declspec(dllexport) void __cdecl InitializeASI() {
    InitializeSubtitleScale();
}

BOOL WINAPI DllMain(HINSTANCE instance,DWORD reason,LPVOID) {
    if(reason==DLL_PROCESS_ATTACH) DisableThreadLibraryCalls(instance);
    return TRUE;
}
#endif
