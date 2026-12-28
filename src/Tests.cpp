#undef NDEBUG
#ifndef SUBTITLE_TEST
#define SUBTITLE_TEST
#endif
#include "SubtitleScale.cpp"
#include <unknwn.h>
#include <cassert>
#include <initializer_list>

static float observedX,observedY,observedSX,observedSY;
static void* observedCanvas;
static void __cdecl MockMeasure(void*,int* w,int* h,const wchar_t*,...) { *w=200; *h=30; }
static void __cdecl MockDraw(void* canvas,float x,float y,const wchar_t*,void*,const void*,float sx,float sy,float spacing,const void* extra) {
    observedCanvas=canvas; observedX=x; observedY=y; observedSX=sx; observedSY=sy;
    assert(spacing==0 && !extra);
}

static void CheckSha256Vectors() {
    unsigned char digest[32];
    char hex[65];
    Sha256Bytes("", 0, digest);
    Sha256Hex(digest, hex);
    assert(!strcmp(hex, "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"));

    Sha256Bytes("abc", 3, digest);
    Sha256Hex(digest, hex);
    assert(!strcmp(hex, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"));

    const char* multiBlock = "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq";
    Sha256Bytes(multiBlock, strlen(multiBlock), digest);
    Sha256Hex(digest, hex);
    assert(!strcmp(hex, "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1"));
}

static void CheckRejectedMutation(const wchar_t* path) {
    // Change one byte in a temporary copy, leaving the supplied EXE untouched.
    wchar_t temporary[MAX_PATH];
    assert(GetTempFileNameW(L"build",L"ass",0,temporary));
    assert(CopyFileW(path,temporary,FALSE));
    HANDLE file=CreateFileW(temporary,GENERIC_READ|GENERIC_WRITE,0,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
    assert(file!=INVALID_HANDLE_VALUE);
    BYTE value; DWORD count;
    assert(ReadFile(file,&value,1,&count,nullptr) && count==1);
    value^=1;
    assert(SetFilePointer(file,0,nullptr,FILE_BEGIN)==0);
    assert(WriteFile(file,&value,1,&count,nullptr) && count==1);
    CloseHandle(file);
    char mutatedHex[65]={};
    bool accepted=SupportedExe(temporary,mutatedHex);
    assert(strlen(mutatedHex)==64);
    assert(!accepted);

    // If this is the stock Steam GOTY EXE, verify the 2-byte Joker DLC patch matches issue #6 whitelist.
    char originalHex[65]={};
    assert(SupportedExe(path,originalHex));
    if(!strcmp(originalHex,"4dac1f5e2ac6710b7378fdce74601f616f4753e3756cb5fda63c7519cc2eb028")) {
        assert(CopyFileW(path,temporary,FALSE));
        file=CreateFileW(temporary,GENERIC_READ|GENERIC_WRITE,0,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
        assert(file!=INVALID_HANDLE_VALUE);
        const BYTE b1=0x0d, b2=0x89;
        assert(SetFilePointer(file,0x12153C6,nullptr,FILE_BEGIN)==0x12153C6);
        assert(WriteFile(file,&b1,1,&count,nullptr) && count==1);
        assert(SetFilePointer(file,0x12153CB,nullptr,FILE_BEGIN)==0x12153CB);
        assert(WriteFile(file,&b2,1,&count,nullptr) && count==1);
        CloseHandle(file);
        char jokerHex[65]={};
        assert(SupportedExe(temporary,jokerHex));
        assert(!strcmp(jokerHex,"ed65ce3c52baca7adaea00cb0e5def3d8a78bd05f7ceacd68a68462e92d8dab2"));
    }
    assert(DeleteFileW(temporary));
}

static void CheckSettingsParser() {
    wchar_t relative[MAX_PATH],ini[MAX_PATH];
    assert(GetTempFileNameW(L"build",L"ini",0,relative));
    assert(GetFullPathNameW(relative,MAX_PATH,ini,nullptr));

    // Legacy offset fallback and validation.
    assert(WritePrivateProfileStringW(L"Subtitles",L"VerticalOffset",L"100",ini));
    assert(ReadVerticalOffsets(ini));
    assert(g_verticalOffset==100 && g_cutsceneVerticalOffset==100);
    assert(WritePrivateProfileStringW(L"Subtitles",L"CutsceneVerticalOffset",L"-50",ini));
    assert(ReadVerticalOffsets(ini));
    assert(g_verticalOffset==100 && g_cutsceneVerticalOffset==-50);
    for(const wchar_t* key:{L"VerticalOffset",L"CutsceneVerticalOffset"}) {
        for(const wchar_t* bad:{L"oops",L"nan",L"inf",L"1001",L"-1001",L"50px"}) {
            assert(WritePrivateProfileStringW(L"Subtitles",key,bad,ini));
            assert(!ReadVerticalOffsets(ini));
            assert(g_verticalOffset==100 && g_cutsceneVerticalOffset==-50);
        }
        assert(WritePrivateProfileStringW(L"Subtitles",key,key[0]==L'V'?L"100":L"-50",ini));
    }
    assert(WritePrivateProfileStringW(L"Subtitles",L"VerticalOffset",L"-1000",ini));
    assert(WritePrivateProfileStringW(L"Subtitles",L"CutsceneVerticalOffset",L"1000",ini));
    assert(ReadVerticalOffsets(ini));
    assert(g_verticalOffset==-1000 && g_cutsceneVerticalOffset==1000);

    // Full settings parser: inline comments, whitespace, boundaries, and invalid Scale/bools.
    assert(WritePrivateProfileStringW(L"Subtitles",nullptr,nullptr,ini));
    SubtitleSettings s{};
    assert(ReadSettings(ini,s));
    assert(s.enabled && s.nativeFont && !s.allowUnlistedExe && s.scale==2.0f && s.verticalOffset==0.0f && s.cutsceneVerticalOffset==0.0f);

    assert(WritePrivateProfileStringW(L"Subtitles",L"Enabled",L"1 ; active",ini));
    assert(WritePrivateProfileStringW(L"Subtitles",L"NativeFont",L"0 ; force bitmap",ini));
    assert(WritePrivateProfileStringW(L"Subtitles",L"AllowUnlistedExe",L"1 ; LAA patched",ini));
    assert(WritePrivateProfileStringW(L"Subtitles",L"Scale",L" 3.25 ; 4K scale ",ini));
    assert(WritePrivateProfileStringW(L"Subtitles",L"VerticalOffset",L" 120 ; gameplay ",ini));
    assert(ReadSettings(ini,s));
    assert(s.enabled && !s.nativeFont && s.allowUnlistedExe && s.scale==3.25f && s.verticalOffset==120.0f && s.cutsceneVerticalOffset==120.0f);

    for(const wchar_t* badScale:{L"0.49",L"4.01",L"2,5",L"abc",L"nan",L"inf",L"-1.0"}) {
        assert(WritePrivateProfileStringW(L"Subtitles",L"Scale",badScale,ini));
        assert(!ReadSettings(ini,s));
    }
    assert(WritePrivateProfileStringW(L"Subtitles",L"Scale",L"0.5",ini));
    assert(ReadSettings(ini,s) && s.scale==0.5f);
    assert(WritePrivateProfileStringW(L"Subtitles",L"Scale",L"4.0",ini));
    assert(ReadSettings(ini,s) && s.scale==4.0f);

    assert(WritePrivateProfileStringW(L"Subtitles",L"NativeFont",L"2",ini));
    assert(!ReadSettings(ini,s));
    assert(WritePrivateProfileStringW(L"Subtitles",L"NativeFont",L"1",ini));

    // When Enabled=0, hooks are skipped cleanly even without tuning other keys.
    assert(WritePrivateProfileStringW(L"Subtitles",L"Enabled",L"0",ini));
    assert(ReadSettings(ini,s) && !s.enabled);

    assert(WritePrivateProfileStringW(L"Subtitles",nullptr,nullptr,ini));
    assert(ReadVerticalOffsets(ini));
    assert(g_verticalOffset==0 && g_cutsceneVerticalOffset==0);
    assert(DeleteFileW(ini));
}

static void CheckStepHooksAndFlags() {
    g_steps[0]=36; g_steps[1]=52; g_stepDelta=16;
    int a0=0,a1=0,a2=0,aNeg=0,c0=0,c1=0;
    DWORD flagsBefore1=0,flagsAfter1=0,flagsBefore2=0,flagsAfter2=0;
    constexpr DWORD kArithmeticFlags = 0x08d5; // OF|SF|ZF|AF|PF|CF

    // Test with ZF=1, CF=0 and verify flags + registers survive untouched.
    __asm {
        xor edx,edx
        cmp edx,edx
        pushfd
        pop flagsBefore1
        xor eax,eax
        call StepEax
        pushfd
        pop flagsAfter1
        mov a0,eax
    }
    assert(a0==36 && (flagsBefore1&kArithmeticFlags)==(flagsAfter1&kArithmeticFlags));

    // Test with CF=1, ZF=0, SF=1 and out-of-range indices (2 and -1) without OOB memory access.
    __asm {
        mov edx,1
        cmp edx,2
        pushfd
        pop flagsBefore2
        mov eax,1
        call StepEax
        pushfd
        pop flagsAfter2
        mov a1,eax

        mov eax,2
        call StepEax
        mov a2,eax

        mov eax,-1
        call StepEax
        mov aNeg,eax

        xor ecx,ecx
        call StepEcx
        mov c0,ecx
        mov ecx,1
        call StepEcx
        mov c1,ecx
    }
    assert(a1==52 && (flagsBefore2&kArithmeticFlags)==(flagsAfter2&kArithmeticFlags));
    assert(a2==68 && aNeg==20 && c0==36 && c1==52);
}

static void CheckInMemorySignatures(BYTE* memory) {
    auto* dos = reinterpret_cast<IMAGE_DOS_HEADER*>(memory);
    dos->e_magic = IMAGE_DOS_SIGNATURE;
    dos->e_lfanew = 0x80;
    auto* nt = reinterpret_cast<IMAGE_NT_HEADERS32*>(memory + dos->e_lfanew);
    nt->Signature = IMAGE_NT_SIGNATURE;
    nt->FileHeader.Machine = IMAGE_FILE_MACHINE_I386;
    nt->OptionalHeader.SizeOfImage = 40579072;
    const BYTE expectedMeasure[10] = {0xb8,0x48,0x20,0x00,0x00,0xe8,0x86,0xf4,0xfd,0x00};
    const BYTE expectedDraw[16]    = {0x55,0x8b,0xec,0x83,0xe4,0xf0,0x81,0xec,0xd4,0x00,0x00,0x00,0x53,0x8b,0x5d,0x18};
    const BYTE expectedWrapper[14] = {0x83,0xec,0x08,0x56,0x8b,0x74,0x24,0x1c,0x57,0x8b,0x7c,0x24,0x24,0x56};
    memcpy(memory + 0x6584b0, expectedMeasure, sizeof(expectedMeasure));
    memcpy(memory + 0x6a7ed0, expectedDraw, sizeof(expectedDraw));
    memcpy(memory + 0x6b00a0, expectedWrapper, sizeof(expectedWrapper));
    assert(VerifyGameCodeSignatures(memory));

    memory[0x6a7ed0] ^= 0xff;
    assert(!VerifyGameCodeSignatures(memory));
    memory[0x6a7ed0] ^= 0xff;
    nt->OptionalHeader.SizeOfImage = 12345;
    assert(!VerifyGameCodeSignatures(memory));
    nt->OptionalHeader.SizeOfImage = 40579072;
    assert(VerifyGameCodeSignatures(memory));
}

int wmain(int argc,wchar_t** argv) {
    std::wstring selfPath = GetDynamicModulePath(nullptr);
    assert(selfPath.size() > 9 && selfPath.find(L"Tests.exe") != std::wstring::npos);
    CheckSha256Vectors();
    g_measure=MockMeasure; g_draw=MockDraw; g_drawLogged=1;
    CheckSettingsParser();
    for(float scale:{1.0f,1.5f,2.0f,2.5f,3.0f}) {
        g_scale=scale;
        for(float offset:{-160.0f,0.0f,160.0f}) {
            g_verticalOffset=offset;
            DrawScaled((void*)1,1000,1900,L"A long subtitle",(void*)2,(void*)3);
            assert(observedCanvas==(void*)1 && observedX==1000-100*scale && observedY==1900+offset);
            assert(observedSX==scale && observedSY==scale);
            DrawScaled((void*)1,1001,1901,L"A long subtitle",(void*)2,(void*)3);
            assert(observedX==1001-100*scale && observedY==1901+offset);
            for(float cutsceneOffset:{-50.0f,0.0f,100.0f}) {
                g_cutsceneVerticalOffset=cutsceneOffset;
                DrawCutsceneScaled((void*)1,1000,1900,L"Video subtitle",(void*)2,(void*)3);
                assert(observedCanvas==(void*)1 && observedX==1000-100*scale && observedY==1900+cutsceneOffset);
                assert(observedSX==scale && observedSY==scale);
                DrawCutsceneScaled((void*)1,1001,1901,L"Video subtitle",(void*)2,(void*)3);
                assert(observedX==1001-100*scale && observedY==1901+cutsceneOffset);
                DrawScaled((void*)1,1000,1900,L"Gameplay subtitle",(void*)2,(void*)3);
                assert(observedY==1900+offset);
            }
        }
    }
    CheckStepHooksAndFlags();
    BYTE* memory=(BYTE*)VirtualAlloc(nullptr,0x960000,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE);
    assert(memory);
    CheckInMemorySignatures(memory);
    Patch patches[kPatchCount]={}; MakePatches(memory,patches);
    const uint32_t expectedDraws[]={0x9458d7,0x945913,0x94594f,0x94598b,0x9459c0,
                                    0x956212,0x95624e,0x95628a,0x9562c6,0x9562fb};
    for(unsigned i=0;i<10;i++) {
        assert(patches[i].at==memory+expectedDraws[i] && patches[i].size==5);
        assert(patches[i].after[0]==0xe8);
        uint32_t relative; memcpy(&relative,patches[i].after+1,4);
        uintptr_t target=(uintptr_t)(patches[i].at+5)+relative;
        assert(target==(uintptr_t)(i<5?DrawScaled:DrawCutsceneScaled));
    }
    for(const auto& p:patches) memcpy(p.at,p.before,p.size);
    patches[12].at[0]^=1;
    assert(!ApplyPatches(patches));
    for(unsigned i=0;i<12;i++) assert(!memcmp(patches[i].at,patches[i].before,patches[i].size));
    patches[12].at[0]^=1;
    DWORD old; assert(VirtualProtect(memory,0x960000,PAGE_EXECUTE_READ,&old));
    assert(ApplyPatches(patches));
    for(const auto& p:patches) {
        assert(!memcmp(p.at,p.after,p.size));
        MEMORY_BASIC_INFORMATION info; assert(VirtualQuery(p.at,&info,sizeof(info)));
        assert(info.Protect==PAGE_EXECUTE_READ);
    }
    VirtualFree(memory,0,MEM_RELEASE);
    if(argc>1) for(int i=1;i<argc;i++) {
        assert(SupportedExe(argv[i]));
        CheckRejectedMutation(argv[i]);
    }
    else puts("SKIP: supported game EXE hash check (supply its absolute path to enable).");
    assert(!SupportedExe(L"build\\Tests.exe"));
    HMODULE asi=LoadLibraryW(L"build\\ArkhamSubtitleScale.asi"); assert(asi);
    assert(GetProcAddress(asi,"InitializeSubtitleScale")!=nullptr);
    assert(GetProcAddress(asi,"InitializeASI")!=nullptr);
    assert(GetProcAddress(asi,"TestNativeFontGPU")==nullptr);
    HMODULE proxy=LoadLibraryW(L"build\\dinput8.dll"); assert(proxy);
    using CreateFn=HRESULT (WINAPI*)(HINSTANCE,DWORD,REFIID,LPVOID*,LPUNKNOWN);
    auto create=(CreateFn)GetProcAddress(proxy,"DirectInput8Create"); assert(create);
    const IID iid={0xbf798031,0x483a,0x4da2,{0xaa,0x99,0x5d,0x64,0xed,0x36,0x97,0x00}};
    IUnknown* input=nullptr;
    HRESULT hr=create(GetModuleHandleW(nullptr),0x0800,iid,(void**)&input,nullptr);
    assert(SUCCEEDED(hr) && input); input->Release();
    puts("PASS: SHA256 NIST vectors, full INI parser/comments/validation, centered draw ABI/scales/offsets, EFLAGS-preserving OOB-safe x86 line hooks, in-memory prologue signatures, patch transaction/protections, EXE SHA256 + Steam Joker DLC hash, InitializeASI export & DirectInput proxy forwarding.");
    return 0;
}
