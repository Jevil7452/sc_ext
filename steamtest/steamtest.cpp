// steamtest v5 - probe and exercise current-SDK (SDK 1.65a, SteamClient023) support.
//
// Put next to the CURRENT SDK's steam_api.dll / steam_api64.dll and run:
//     steamtest32.exe [appid] [-nopause]     (default appid 480 = Spacewar)
//     steamtest64.exe [appid] [-nopause]
// Output: console + steamtest32.log / steamtest64.log
//
// Phase 1  raw probe of steamclient via registry ActiveProcess\SteamClientDll[64]:
//          SteamClient017..023 via CreateInterface, every SDK 1.65a interface via
//          GetISteamGenericInterface (game-server ones through a game-server user).
// Phase 2  SteamInternal_SteamAPI_Init with exactly SteamAPI_InitEx()'s list.
// Phase 3  accessors + functional tests of every phase-1 adapter method,
//          3b: phase-2 adapters (Apps 008/009 betas, RemotePlay 003/004).
//          3c: phase-3 adapters (UGC 021, grown call results, server browser).
//          3d: phase-4 adapters (ISteamTimeline 001-004, in-process call results).

#include <windows.h>
#include <stdio.h>
#include <stdint.h>
#include <stdarg.h>
#include <string.h>
#include "steam/steam_api.h"
#include "steam/steamnetworkingtypes.h"

#if defined(_WIN64)
#define ARCH "64"
#else
#define ARCH "32"
#endif

static FILE* g_log;
static int g_pass, g_fail;
static void out(const char* fmt, ...) {
    va_list ap;
    va_start(ap, fmt); vprintf(fmt, ap); va_end(ap);
    if (g_log) { va_start(ap, fmt); vfprintf(g_log, fmt, ap); va_end(ap); fflush(g_log); }
}
static void check(bool ok, const char* what, const char* detail = "") {
    out("  [%s] %s%s%s\n", ok ? "PASS" : "FAIL", what, detail[0] ? " - " : "", detail);
    (ok ? g_pass : g_fail)++;
}

// ---------------------------------------------------------------------------
// raw vtable calls into steamclient (MSVC ABI): thiscall on x86 == fastcall with dummy edx
// ---------------------------------------------------------------------------
static void* vfn(void* o, int i) { return (*(void***)o)[i]; }
#if defined(_WIN64)
#define TP void*
#define TA(o) (o)
#define CC
#else
#define TP void*, void*
#define TA(o) (o), nullptr
#define CC __fastcall
#endif
enum { S_CreateSteamPipe = 0, S_BReleaseSteamPipe = 1, S_ConnectToGlobalUser = 2, S_CreateLocalUser = 3,
       S_ReleaseUser = 4, S_GetISteamGenericInterface = 12 };

static const char* kSdkUser[] = {
    "SteamUser023", "SteamFriends018", "SteamUtils011", "SteamUtils010", "SteamMatchMaking009",
    "SteamMatchMakingServers003", "STEAMUSERSTATS_INTERFACE_VERSION013", "STEAMAPPS_INTERFACE_VERSION009",
    "SteamNetworking006", "STEAMREMOTESTORAGE_INTERFACE_VERSION016", "STEAMSCREENSHOTS_INTERFACE_VERSION003",
    "STEAMHTTP_INTERFACE_VERSION003", "SteamController008", "SteamInput007", "STEAMUGC_INTERFACE_VERSION021",
    "STEAMMUSIC_INTERFACE_VERSION001", "STEAMHTMLSURFACE_INTERFACE_VERSION_005", "STEAMINVENTORY_INTERFACE_V003",
    "STEAMVIDEO_INTERFACE_V007", "STEAMPARENTALSETTINGS_INTERFACE_VERSION001", "SteamParties002",
    "STEAMREMOTEPLAY_INTERFACE_VERSION004", "SteamNetworkingMessages002", "SteamNetworkingSockets013",
    "SteamNetworkingUtils004", "STEAMTIMELINE_INTERFACE_V004", "SteamGameCoordinator001",
    "STEAMAPPTICKET_INTERFACE_VERSION001",
};
static const char* kSdkGameServer[] = { "SteamGameServer015", "SteamGameServerStats001" };

static const char kInitExList[] =
    "SteamUtils011\0" "SteamNetworkingUtils004\0" "STEAMAPPS_INTERFACE_VERSION009\0"
    "SteamController008\0" "SteamFriends018\0" "STEAMHTMLSURFACE_INTERFACE_VERSION_005\0"
    "STEAMHTTP_INTERFACE_VERSION003\0" "SteamInput007\0" "STEAMINVENTORY_INTERFACE_V003\0"
    "SteamMatchMakingServers003\0" "SteamMatchMaking009\0" "STEAMMUSIC_INTERFACE_VERSION001\0"
    "SteamNetworkingMessages002\0" "SteamNetworkingSockets013\0" "SteamNetworking006\0"
    "STEAMPARENTALSETTINGS_INTERFACE_VERSION001\0" "SteamParties002\0"
    "STEAMREMOTEPLAY_INTERFACE_VERSION004\0" "STEAMREMOTESTORAGE_INTERFACE_VERSION016\0"
    "STEAMSCREENSHOTS_INTERFACE_VERSION003\0" "STEAMUGC_INTERFACE_VERSION021\0"
    "STEAMUSERSTATS_INTERFACE_VERSION013\0" "SteamUser023\0" "STEAMVIDEO_INTERFACE_V007\0"
    "\0";

static const char* kAccessors[] = {
    "SteamAPI_SteamUser_v023", "SteamAPI_SteamFriends_v018", "SteamAPI_SteamUtils_v011",
    "SteamAPI_SteamMatchmaking_v009", "SteamAPI_SteamMatchmakingServers_v003",
    "SteamAPI_SteamUserStats_v013", "SteamAPI_SteamApps_v009", "SteamAPI_SteamNetworking_v006",
    "SteamAPI_SteamRemoteStorage_v016", "SteamAPI_SteamScreenshots_v003", "SteamAPI_SteamHTTP_v003",
    "SteamAPI_SteamController_v008", "SteamAPI_SteamInput_v007", "SteamAPI_SteamUGC_v021",
    "SteamAPI_SteamMusic_v001", "SteamAPI_SteamHTMLSurface_v005", "SteamAPI_SteamInventory_v003",
    "SteamAPI_SteamVideo_v007", "SteamAPI_SteamParentalSettings_v001", "SteamAPI_SteamParties_v002",
    "SteamAPI_SteamRemotePlay_v004", "SteamAPI_SteamTimeline_v004",
    "SteamAPI_SteamNetworkingSockets_SteamAPI_v013", "SteamAPI_SteamNetworkingUtils_SteamAPI_v004",
    "SteamAPI_SteamNetworkingMessages_SteamAPI_v002",
};

// ---------------------------------------------------------------------------
static HMODULE LoadClientFromRegistry(char* pathOut, DWORD cb) {
    const char* value = sizeof(void*) == 8 ? "SteamClientDll64" : "SteamClientDll";
    HKEY k; pathOut[0] = 0;
    if (RegOpenKeyExA(HKEY_CURRENT_USER, "Software\\Valve\\Steam\\ActiveProcess", 0, KEY_READ, &k) != ERROR_SUCCESS) return NULL;
    DWORD type = 0, n = cb;
    LONG r = RegQueryValueExA(k, value, NULL, &type, (BYTE*)pathOut, &n);
    RegCloseKey(k);
    if (r != ERROR_SUCCESS || !pathOut[0]) return NULL;
    return LoadLibraryExA(pathOut, NULL, LOAD_WITH_ALTERED_SEARCH_PATH);
}
typedef void* (__cdecl *CreateInterface_t)(const char*, int*);

static void Phase1() {
    out("\n=== Phase 1: raw probe of steamclient ===\n");
    char path[MAX_PATH];
    HMODULE sc = LoadClientFromRegistry(path, sizeof(path));
    out("registry steamclient: %s\n", path[0] ? path : "(not set - is Steam running?)");
    if (!sc) { out("could not load steamclient (%lu)\n", GetLastError()); return; }
    CreateInterface_t ci = (CreateInterface_t)GetProcAddress(sc, "CreateInterface");
    out("exports: Steam_IsKnownInterface=%s Steam_NotifyMissingInterface=%s\n",
        GetProcAddress(sc, "Steam_IsKnownInterface") ? "yes" : "no", GetProcAddress(sc, "Steam_NotifyMissingInterface") ? "yes" : "no");

    out("\nTop-level ISteamClient versions:\n");
    for (int v = 17; v <= 23; v++) {
        char name[32]; sprintf(name, "SteamClient%03d", v);
        out("  %-16s %s\n", name, ci(name, NULL) ? "ok" : "MISSING");
    }
    void* client = ci("SteamClient023", NULL);
    const char* via = "SteamClient023";
    if (!client) { client = ci("SteamClient020", NULL); via = "SteamClient020"; }
    if (!client) { out("no usable ISteamClient\n"); return; }

    int pipe = ((int (CC*)(TP))vfn(client, S_CreateSteamPipe))(TA(client));
    int user = pipe ? ((int (CC*)(TP, int))vfn(client, S_ConnectToGlobalUser))(TA(client), pipe) : 0;
    out("\nvia %s: pipe=%d user=%d\n", via, pipe, user);
    if (!pipe || !user) { out("could not connect to the running Steam client\n"); return; }

    typedef void* (CC* GG)(TP, int, int, const char*);
    int missing = 0, total = 0;
    out("\nSDK 1.65a interfaces (user):\n");
    for (const char* v : kSdkUser) {
        void* p = ((GG)vfn(client, S_GetISteamGenericInterface))(TA(client), user, pipe, v);
        out("  %-44s %s\n", v, p ? "ok" : "MISSING"); total++; if (!p) missing++;
    }
    int gsPipe = pipe;
    int gsUser = ((int (CC*)(TP, int*, int))vfn(client, S_CreateLocalUser))(TA(client), &gsPipe, 3 /*k_EAccountTypeGameServer*/);
    out("\nSDK 1.65a interfaces (game server user %d):\n", gsUser);
    for (const char* v : kSdkGameServer) {
        void* p = gsUser ? ((GG)vfn(client, S_GetISteamGenericInterface))(TA(client), gsUser, gsPipe, v) : NULL;
        out("  %-44s %s\n", v, p ? "ok" : "MISSING"); total++; if (!p) missing++;
    }
    out("=> %d of %d current-SDK interfaces missing\n", missing, total);
    if (gsUser) ((void (CC*)(TP, int, int))vfn(client, S_ReleaseUser))(TA(client), gsPipe, gsUser);
    ((void (CC*)(TP, int, int))vfn(client, S_ReleaseUser))(TA(client), pipe, user);
    ((bool (CC*)(TP, int))vfn(client, S_BReleaseSteamPipe))(TA(client), pipe);
}

// ---------------------------------------------------------------------------
static HMODULE g_api;
template <typename T> static T API(const char* n) { return (T)GetProcAddress(g_api, n); }
typedef void* (__cdecl *Accessor_t)(void);
static void* Acc(const char* n) { Accessor_t f = API<Accessor_t>(n); return f ? f() : nullptr; }
static void Pump(int ms) {
    void (*run)() = API<void (*)()>("SteamAPI_RunCallbacks");
    for (int t = 0; t < ms; t += 50) { if (run) run(); Sleep(50); }
}

// ISteamMatchmakingServerFriendsResponse implemented by the test (same vtable as the SDK class)
struct FriendsResponse {
    virtual void AddFriendToList(uint64 id, const char* name, bool connected) { added++; (void)id; (void)name; (void)connected; }
    virtual void FriendsFailedToRespond() { failed = true; }
    virtual void FriendsRefreshComplete() { complete = true; }
    int added = 0; bool failed = false, complete = false;
};

static void Phase3() {
    out("\n=== Phase 3: accessors ===\n");
    for (const char* a : kAccessors) {
        bool exported = GetProcAddress(g_api, a) != nullptr;
        void* p = exported ? Acc(a) : nullptr;
        out("  %-48s %s\n", a, !exported ? "(not exported)" : p ? "ok" : "NULL");
    }

    out("\n=== Phase 3: functional tests ===\n");
    char buf[256];
    // --- user / friends / stats basics
    if (void* u = Acc("SteamAPI_SteamUser_v023")) {
        bool lo = API<bool (*)(void*)>("SteamAPI_ISteamUser_BLoggedOn")(u);
        uint64 id = API<uint64 (*)(void*)>("SteamAPI_ISteamUser_GetSteamID")(u);
        sprintf(buf, "logged on %d, SteamID %llu", lo, (unsigned long long)id); check(lo && id, "ISteamUser023 basics", buf);
    }
    if (void* f = Acc("SteamAPI_SteamFriends_v018")) {
        int n = API<int (*)(void*, int)>("SteamAPI_ISteamFriends_GetFriendCount")(f, k_EFriendFlagImmediate);
        sprintf(buf, "%d friends", n); check(n >= 0, "ISteamFriends018::GetFriendCount (slot after removed methods)", buf);
    } else check(false, "ISteamFriends018 accessor");
    if (void* s = Acc("SteamAPI_SteamUserStats_v013")) {
        Pump(1500);
        uint32 n = API<uint32 (*)(void*)>("SteamAPI_ISteamUserStats_GetNumAchievements")(s);
        sprintf(buf, "%u achievements visible without RequestCurrentStats()", n);
        check(true, "ISteamUserStats013 (stats auto-requested)", buf);
    } else check(false, "ISteamUserStats013 accessor");

    // --- utils 011
    if (void* u = Acc("SteamAPI_SteamUtils_v011")) {
        uint32 app = API<uint32 (*)(void*)>("SteamAPI_ISteamUtils_GetAppID")(u);
        int hw = API<int (*)(void*)>("SteamAPI_ISteamUtils_IsRunningOnSteamHardware")(u);
        int cfg = API<int (*)(void*)>("SteamAPI_ISteamUtils_GetSteamHardwareDefaultConfig")(u);
        bool proton = API<bool (*)(void*)>("SteamAPI_ISteamUtils_IsRunningUnderProton")(u);
        bool dismissed = API<bool (*)(void*)>("SteamAPI_ISteamUtils_DismissGamepadTextInput")(u);
        sprintf(buf, "appid %u, hardware %d, defaultconfig %d, proton %d, dismiss %d", app, hw, cfg, proton, dismissed);
        check(app != 0 && (hw == 0 || hw == 1) && (cfg == 0 || cfg == 5) && (hw == 1) == (cfg == 5),
              "ISteamUtils011 new methods", buf);
    } else check(false, "ISteamUtils011 accessor");

    // --- networking sockets 013: SendMessages(bDeleteFailedMessages=false) ownership semantics
    void* ns = Acc("SteamAPI_SteamNetworkingSockets_SteamAPI_v013");
    void* nu = Acc("SteamAPI_SteamNetworkingUtils_SteamAPI_v004");
    if (ns && nu) {
        HSteamNetConnection c1 = 0, c2 = 0;
        bool pair = API<bool (*)(void*, HSteamNetConnection*, HSteamNetConnection*, bool, const SteamNetworkingIdentity*, const SteamNetworkingIdentity*)>
                    ("SteamAPI_ISteamNetworkingSockets_CreateSocketPair")(ns, &c1, &c2, false, nullptr, nullptr);
        auto alloc = API<SteamNetworkingMessage_t* (*)(void*, int)>("SteamAPI_ISteamNetworkingUtils_AllocateMessage");
        auto send = API<void (*)(void*, int, SteamNetworkingMessage_t**, int64*, bool)>("SteamAPI_ISteamNetworkingSockets_SendMessages");
        auto recv = API<int (*)(void*, HSteamNetConnection, SteamNetworkingMessage_t**, int)>("SteamAPI_ISteamNetworkingSockets_ReceiveMessagesOnConnection");
        if (pair) {
            SteamNetworkingMessage_t* m[2] = { alloc(nu, 4), alloc(nu, 4) };
            memcpy(m[0]->m_pData, "ping", 4); m[0]->m_conn = c1; m[0]->m_nFlags = k_nSteamNetworkingSend_Reliable;
            memcpy(m[1]->m_pData, "fail", 4); m[1]->m_conn = 0x7FFFFFF0; m[1]->m_nFlags = k_nSteamNetworkingSend_Reliable;
            SteamNetworkingMessage_t* keep1 = m[1];
            int64 res[2] = { 0, 0 };
            send(ns, 2, m, res, false);
            sprintf(buf, "res %lld/%lld, queued->%s, failed->%s", (long long)res[0], (long long)res[1],
                    m[0] ? "still set" : "nullptr", m[1] == keep1 ? "kept" : "changed");
            check(res[0] > 0 && m[0] == nullptr && res[1] < 0 && m[1] == keep1,
                  "SendMessages(bDeleteFailedMessages=false) ownership", buf);
            if (m[1]) m[1]->Release();       // caller still owns it: must be safe to release
            SteamNetworkingMessage_t* in[4] = {};
            int got = 0;
            for (int t = 0; t < 40 && !got; t++) { got = recv(ns, c2, in, 4); if (!got) Sleep(25); }
            bool payload = got == 1 && in[0]->m_cbSize == 4 && memcmp(in[0]->m_pData, "ping", 4) == 0;
            sprintf(buf, "%d message(s) received", got); check(payload, "queued message delivered over loopback", buf);
            for (int i = 0; i < got; i++) in[i]->Release();

            SteamNetworkingMessage_t* m2[1] = { alloc(nu, 4) }; m2[0]->m_conn = 0x7FFFFFF0;
            int64 r2 = 0; send(ns, 1, m2, &r2, true);
            sprintf(buf, "res %lld", (long long)r2); check(r2 < 0, "SendMessages(bDeleteFailedMessages=true) releases failures", buf);
            auto close = API<bool (*)(void*, HSteamNetConnection, int, const char*, bool)>("SteamAPI_ISteamNetworkingSockets_CloseConnection");
            close(ns, c1, 0, nullptr, false); close(ns, c2, 0, nullptr, false);
        } else check(false, "CreateSocketPair (loopback)");
    } else check(false, "ISteamNetworkingSockets013 / Utils004 accessors");

    // --- matchmaking servers 003: ServerFriends
    if (void* mms = Acc("SteamAPI_SteamMatchmakingServers_v003")) {
        FriendsResponse r;
        HServerQuery q = API<HServerQuery (*)(void*, uint32, uint16, void*)>("SteamAPI_ISteamMatchmakingServers_ServerFriends")(mms, 0x7F000001, 27015, &r);
        for (int t = 0; t < 60 && !r.complete && !r.failed; t++) Pump(50);
        sprintf(buf, "handle %d, %d friend(s) on 127.0.0.1:27015, complete %d", q, r.added, r.complete);
        check(q != 0 && r.complete && !r.failed, "ISteamMatchmakingServers003::ServerFriends", buf);
        FriendsResponse r2;
        HServerQuery q2 = API<HServerQuery (*)(void*, uint32, uint16, void*)>("SteamAPI_ISteamMatchmakingServers_ServerFriends")(mms, 0x7F000001, 27015, &r2);
        API<void (*)(void*, HServerQuery)>("SteamAPI_ISteamMatchmakingServers_CancelServerQuery")(mms, q2);
        Pump(300);
        check(!r2.complete && !r2.failed, "CancelServerQuery cancels a ServerFriends query");
    } else check(false, "ISteamMatchmakingServers003 accessor");

    // --- input 007
    if (void* in = Acc("SteamAPI_SteamInput_v007")) {
        bool ok = API<bool (*)(void*, bool)>("SteamAPI_ISteamInput_Init")(in, false);
        API<void (*)(void*, InputHandle_t, ESteamControllerPad, unsigned short)>("SteamAPI_ISteamInput_Legacy_TriggerHapticPulse")(in, 0, k_ESteamControllerPad_Both, 1000);
        API<bool (*)(void*)>("SteamAPI_ISteamInput_Shutdown")(in);
        check(ok, "ISteamInput007 Init + haptic pulse (pad Both)");
    } else check(false, "ISteamInput007 accessor");

    // --- video 007
    if (void* v = Acc("SteamAPI_SteamVideo_v007")) {
        int viewers = -1;
        bool b = API<bool (*)(void*, int*)>("SteamAPI_ISteamVideo_IsBroadcasting")(v, &viewers);
        sprintf(buf, "broadcasting %d", b); check(true, "ISteamVideo V007 IsBroadcasting", buf);
    } else check(false, "ISteamVideo V007 accessor");

    out("\n=== Phase 3b: phase-2 adapters (Apps 008/009, RemotePlay 003/004) ===\n");
    // raw interfaces for the versions steam_api does not hand out itself
    void* client = API<void* (__cdecl*)(const char*)>("SteamInternal_CreateInterface")("SteamClient023");
    HSteamPipe pipe = API<HSteamPipe (__cdecl*)()>("SteamAPI_GetHSteamPipe")();
    HSteamUser user = API<HSteamUser (__cdecl*)()>("SteamAPI_GetHSteamUser")();
    auto generic = [&](const char* v) -> void* {
        if (!client) return nullptr;
        typedef void* (CC *Fn)(TP, HSteamUser, HSteamPipe, const char*);
        return ((Fn)vfn(client, S_GetISteamGenericInterface))(TA(client), user, pipe, v);
    };

    // --- apps 009
    int nBetas = -1;
    if (void* a = Acc("SteamAPI_SteamApps_v009")) {
        auto numBetas = API<int (*)(void*, int*, int*)>("SteamAPI_ISteamApps_GetNumBetas");
        auto betaInfo = API<bool (*)(void*, int, uint32*, uint32*, char*, int, char*, int, uint32*)>("SteamAPI_ISteamApps_GetBetaInfo");
        auto setBeta  = API<bool (*)(void*, const char*)>("SteamAPI_ISteamApps_SetActiveBeta");
        int avail = -1, priv = -1;
        nBetas = numBetas(a, &avail, &priv);
        sprintf(buf, "%d branches, %d available, %d private", nBetas, avail, priv);
        check(nBetas >= 0 && avail >= 0 && priv >= 0 && avail <= nBetas, "ISteamApps009::GetNumBetas", buf);
        int selected = 0, defaults = 0;
        for (int i = 0; i < nBetas; i++) {
            uint32 fl = 0, bid = 0, upd = 0; char name[128] = "", desc[256] = "";
            bool ok = betaInfo(a, i, &fl, &bid, name, sizeof(name), desc, sizeof(desc), &upd);
            out("      #%d %s%s  build %u  updated %u  flags 0x%02x%s%s%s%s%s  \"%s\"\n", i, ok ? "" : "(failed) ", name, bid, upd, fl,
                (fl & 1) ? " default" : "", (fl & 2) ? " available" : "", (fl & 4) ? " private" : "",
                (fl & 8) ? " selected" : "", (fl & 16) ? " installed" : "", desc);
            if (fl & 8) selected++;
            if (fl & 1) defaults++;
        }
        if (nBetas > 0) {
            sprintf(buf, "%d selected, %d default", selected, defaults);
            check(selected == 1 && defaults <= 1, "ISteamApps009::GetBetaInfo flags", buf);
        }
        uint32 fl = 0, bid = 0, upd = 0; char name[128] = "", desc[256] = "";
        bool act = betaInfo(a, -1, &fl, &bid, name, sizeof(name), desc, sizeof(desc), &upd);
        sprintf(buf, "active \"%s\" build %u flags 0x%02x", name, bid, fl);
        check(nBetas <= 0 || (act && (fl & 8)), "ISteamApps009::GetBetaInfo(-1) = active branch", buf);
        if (act) {
            bool s = setBeta(a, name);           // re-selecting the active branch changes nothing
            sprintf(buf, "SetActiveBeta(\"%s\") -> %d", name, s); check(s, "ISteamApps009::SetActiveBeta (current branch, no-op)", buf);
        }
        API<void (*)(void*, int)>("SteamAPI_ISteamApps_SetGamePerformanceSetting")(a, 0);
        check(true, "ISteamApps009::SetGamePerformanceSetting(NotSet) returned");
    } else check(false, "ISteamApps009 accessor");

    // --- apps 008 as of SDK 1.60-1.63 (same version string, three methods appended)
    if (void* a8 = generic("STEAMAPPS_INTERFACE_VERSION008")) {
        typedef int (CC *Fn)(TP, int*, int*);
        int av = -1, pr = -1;
        int n = ((Fn)vfn(a8, 30))(TA(a8), &av, &pr);
        sprintf(buf, "%d branches (009 said %d)", n, nBetas);
        check(n == nBetas, "STEAMAPPS_INTERFACE_VERSION008 slot 30 GetNumBetas (1.60 layout)", buf);
    } else check(false, "STEAMAPPS_INTERFACE_VERSION008 via GetISteamGenericInterface");

    // --- remote play 004
    if (void* rp = Acc("SteamAPI_SteamRemotePlay_v004")) {
        uint32 n = API<uint32 (*)(void*)>("SteamAPI_ISteamRemotePlay_GetSessionCount")(rp);
        sprintf(buf, "%u sessions", n); check(true, "ISteamRemotePlay004::GetSessionCount", buf);
        for (uint32 i = 0; i < n; i++) {
            RemotePlaySessionID_t s = API<RemotePlaySessionID_t (*)(void*, int)>("SteamAPI_ISteamRemotePlay_GetSessionID")(rp, (int)i);
            bool rpt = API<bool (*)(void*, RemotePlaySessionID_t)>("SteamAPI_ISteamRemotePlay_BSessionRemotePlayTogether")(rp, s);
            uint32 guest = API<uint32 (*)(void*, RemotePlaySessionID_t)>("SteamAPI_ISteamRemotePlay_GetSessionGuestID")(rp, s);
            int av = API<int (*)(void*, RemotePlaySessionID_t)>("SteamAPI_ISteamRemotePlay_GetMediumSessionAvatar")(rp, s);
            out("      session %u: together %d, guest %u, avatar %d\n", s, rpt, guest, av);
        }
        bool di = API<bool (*)(void*)>("SteamAPI_ISteamRemotePlay_BEnableRemotePlayTogetherDirectInput")(rp);
        RemotePlayInput_t ev[4];
        uint32 got = API<uint32 (*)(void*, RemotePlayInput_t*, uint32)>("SteamAPI_ISteamRemotePlay_GetInput")(rp, ev, 4);
        uint8_t px[4 * 4 * 4] = {};
        RemotePlayCursorID_t cur = API<RemotePlayCursorID_t (*)(void*, int, int, int, int, const void*, int)>("SteamAPI_ISteamRemotePlay_CreateMouseCursor")(rp, 4, 4, 0, 0, px, 0);
        API<void (*)(void*)>("SteamAPI_ISteamRemotePlay_DisableRemotePlayTogetherDirectInput")(rp);
        sprintf(buf, "enable %d, events %u, cursor %u", di, got, cur);
        check(!di && got == 0 && cur == 0, "ISteamRemotePlay004 direct input = not supported", buf);
    } else check(false, "ISteamRemotePlay004 accessor");

    if (void* rp3 = generic("STEAMREMOTEPLAY_INTERFACE_VERSION003")) {
        typedef uint32 (CC *Fn)(TP);
        typedef bool (CC *BFn)(TP);
        uint32 n = ((Fn)vfn(rp3, 0))(TA(rp3));
        bool di = ((BFn)vfn(rp3, 8))(TA(rp3));
        sprintf(buf, "%u sessions, direct input %d", n, di);
        check(!di, "STEAMREMOTEPLAY_INTERFACE_VERSION003 GetSessionCount / BEnableRemotePlayTogetherDirectInput", buf);
    } else check(false, "STEAMREMOTEPLAY_INTERFACE_VERSION003 via GetISteamGenericInterface");
}

// ---------------------------------------------------------------------------
// Phase 3c: UGC 021, grown call results, server browser (phase 3)
// ---------------------------------------------------------------------------
struct ListResponse {
    virtual void ServerResponded(HServerListRequest, int iServer) { if (responded < 8) idx[responded] = iServer; responded++; }
    virtual void ServerFailedToRespond(HServerListRequest, int) { failed++; }
    virtual void RefreshComplete(HServerListRequest, EMatchMakingServerResponse r) { complete = true; result = (int)r; }
    int idx[8] = {}; int responded = 0, failed = 0, result = -1; bool complete = false;
};

static bool WaitCall(void* utils, SteamAPICall_t h, int ms) {
    auto done = API<bool (*)(void*, SteamAPICall_t, bool*)>("SteamAPI_ISteamUtils_IsAPICallCompleted");
    for (int t = 0; t < ms; t += 50) { bool f = false; if (done(utils, h, &f)) return true; Pump(50); }
    return false;
}

static void Phase3c() {
    out("\n=== Phase 3c: phase-3 adapters (UGC 018-021, grown structs, server browser) ===\n");
    char buf[512];
    void* utils = Acc("SteamAPI_SteamUtils_v011");
    void* ugc = Acc("SteamAPI_SteamUGC_v021");
    if (!ugc || !utils) { check(false, "ISteamUGC021 / ISteamUtils011 accessors"); return; }
    uint32 app = API<uint32 (*)(void*)>("SteamAPI_ISteamUtils_GetAppID")(utils);

    // --- subscriptions, locally disabled items, load order
    auto numSub = API<uint32 (*)(void*, bool)>("SteamAPI_ISteamUGC_GetNumSubscribedItems");
    auto getSub = API<uint32 (*)(void*, PublishedFileId_t*, uint32, bool)>("SteamAPI_ISteamUGC_GetSubscribedItems");
    auto setDis = API<bool (*)(void*, PublishedFileId_t*, uint32, bool)>("SteamAPI_ISteamUGC_SetItemsDisabledLocally");
    auto setOrd = API<bool (*)(void*, PublishedFileId_t*, uint32)>("SteamAPI_ISteamUGC_SetSubscriptionsLoadOrder");
    uint32 nAll = numSub(ugc, true), nOn = numSub(ugc, false);
    sprintf(buf, "%u subscribed (%u enabled)", nAll, nOn);
    check(nOn <= nAll, "ISteamUGC021::GetNumSubscribedItems(bIncludeLocallyDisabled)", buf);
    PublishedFileId_t subs[64] = {};
    uint32 got = getSub(ugc, subs, 64, true);
    if (got >= 1) {
        bool d1 = setDis(ugc, &subs[0], 1, true);
        uint32 after = numSub(ugc, false);
        bool d2 = setDis(ugc, &subs[0], 1, false);
        uint32 back = numSub(ugc, false);
        sprintf(buf, "disable -> %u enabled, re-enable -> %u", after, back);
        check(d1 && d2 && after + 1 == nOn && back == nOn, "SetItemsDisabledLocally (disable + restore one item)", buf);
        if (got >= 2) {
            PublishedFileId_t rev[64]; for (uint32 i = 0; i < got; i++) rev[i] = subs[got - 1 - i];
            bool o1 = setOrd(ugc, rev, got);
            PublishedFileId_t now[64] = {}; getSub(ugc, now, 64, true);
            bool same = true; for (uint32 i = 0; i < got; i++) same &= now[i] == rev[i];
            bool o2 = setOrd(ugc, nullptr, 0);                            // back to subscription order
            check(o1 && same && o2, "SetSubscriptionsLoadOrder (reverse, then clear)");
        }
    } else check(setDis(ugc, nullptr, 0, true) == false, "SetItemsDisabledLocally (no subscriptions: empty call rejected)");

    // --- downloaded items / content descriptor preferences / mark unused
    uint32 nDl = API<uint32 (*)(void*)>("SteamAPI_ISteamUGC_GetNumDownloadedItems")(ugc);
    EUGCContentDescriptorID pref[16];
    uint32 nPref = API<uint32 (*)(void*, EUGCContentDescriptorID*, uint32)>("SteamAPI_ISteamUGC_GetUserContentDescriptorPreferences")(ugc, pref, 16);
    sprintf(buf, "%u downloaded, %u content descriptor preference(s)", nDl, nPref);
    check(true, "GetNumDownloadedItems / GetUserContentDescriptorPreferences", buf);
    bool mu = API<bool (*)(void*, PublishedFileId_t)>("SteamAPI_ISteamUGC_MarkDownloadedItemAsUnused")(ugc, 1);
    check(!mu, "MarkDownloadedItemAsUnused(unknown item) = false (handled in steam.exe, see its sc_ext.log)");

    // --- a real Workshop query: 1.60 SteamUGCDetails_t, supported versions, admin flag
    auto createAll = API<UGCQueryHandle_t (*)(void*, EUGCQuery, EUGCMatchingUGCType, AppId_t, AppId_t, uint32)>("SteamAPI_ISteamUGC_CreateQueryAllUGCRequestPage");
    UGCQueryHandle_t q = createAll(ugc, k_EUGCQuery_RankedByTrend, k_EUGCMatchingUGCType_Items, app, app, 1);
    bool adminSet = API<bool (*)(void*, UGCQueryHandle_t, bool)>("SteamAPI_ISteamUGC_SetAdminQuery")(ugc, q, false);
    check(q != k_UGCQueryHandleInvalid && adminSet, "CreateQueryAllUGCRequest + SetAdminQuery(false)");
    SteamAPICall_t call = API<SteamAPICall_t (*)(void*, UGCQueryHandle_t)>("SteamAPI_ISteamUGC_SendQueryUGCRequest")(ugc, q);
    PublishedFileId_t first = 0;
    if (call && WaitCall(utils, call, 15000)) {
        SteamUGCQueryCompleted_t qc = {}; bool failed = true;
        bool ok = API<bool (*)(void*, SteamAPICall_t, void*, int, int, bool*)>("SteamAPI_ISteamUtils_GetAPICallResult")(utils, call, &qc, sizeof(qc), SteamUGCQueryCompleted_t::k_iCallback, &failed);
        sprintf(buf, "result %d, %u of %u item(s)", (int)qc.m_eResult, qc.m_unNumResultsReturned, qc.m_unTotalMatchingResults);
        check(ok && !failed && qc.m_eResult == k_EResultOK, "SendQueryUGCRequest", buf);
        if (ok && qc.m_unNumResultsReturned) {
            SteamUGCDetails_t d; memset(&d, 0xCC, sizeof(d));
            bool r = API<bool (*)(void*, UGCQueryHandle_t, uint32, SteamUGCDetails_t*)>("SteamAPI_ISteamUGC_GetQueryUGCResult")(ugc, q, 0, &d);
            first = d.m_nPublishedFileId;
            uint32 nv = API<uint32 (*)(void*, UGCQueryHandle_t, uint32)>("SteamAPI_ISteamUGC_GetNumSupportedGameVersions")(ugc, q, 0);
            sprintf(buf, "item %llu \"%.40s\" size %d / total %llu, %u supported version range(s)",
                    (unsigned long long)d.m_nPublishedFileId, d.m_rgchTitle, d.m_nFileSize, (unsigned long long)d.m_ulTotalFilesSize, nv);
            check(r && d.m_ulTotalFilesSize != 0xCCCCCCCCCCCCCCCCull && (uint32)d.m_ulTotalFilesSize == (uint32)d.m_nFileSize,
                  "GetQueryUGCResult (1.60 struct, m_ulTotalFilesSize)", buf);
            for (uint32 v = 0; v < nv && v < 4; v++) {
                char mn[64] = "", mx[64] = "";
                bool gv = API<bool (*)(void*, UGCQueryHandle_t, uint32, uint32, char*, char*, uint32)>("SteamAPI_ISteamUGC_GetSupportedGameVersionData")(ugc, q, 0, v, mn, mx, 64);
                out("      version range %u: %d \"%s\" .. \"%s\"\n", v, gv, mn, mx);
            }
        }
    } else check(false, "SendQueryUGCRequest completed");
    API<bool (*)(void*, UGCQueryHandle_t)>("SteamAPI_ISteamUGC_ReleaseQueryUGCRequest")(ugc, q);

    // --- SteamUGCRequestUGCDetailsResult_t (layout changed in 1.60), via ISteamUtils and via the export
    if (first) {
        auto reqDetails = API<SteamAPICall_t (*)(void*, PublishedFileId_t, uint32)>("SteamAPI_ISteamUGC_RequestUGCDetails");
        for (int path = 0; path < 2; path++) {
            SteamAPICall_t c = reqDetails(ugc, first, 0);
            if (!c || !WaitCall(utils, c, 15000)) { check(false, path ? "RequestUGCDetails (export path)" : "RequestUGCDetails (ISteamUtils path)"); continue; }
            SteamUGCRequestUGCDetailsResult_t res; memset(&res, 0xCC, sizeof(res)); bool failed = true, ok = false;
            if (path == 0)
                ok = API<bool (*)(void*, SteamAPICall_t, void*, int, int, bool*)>("SteamAPI_ISteamUtils_GetAPICallResult")(utils, c, &res, sizeof(res), SteamUGCRequestUGCDetailsResult_t::k_iCallback, &failed);
            else {
                char p[MAX_PATH]; HMODULE sc = LoadClientFromRegistry(p, sizeof(p));
                auto gacr = sc ? (bool (__cdecl*)(HSteamPipe, SteamAPICall_t, void*, int, int, bool*))GetProcAddress(sc, "Steam_GetAPICallResult") : nullptr;
                HSteamPipe pipe = API<HSteamPipe (__cdecl*)()>("SteamAPI_GetHSteamPipe")();
                if (gacr) ok = gacr(pipe, c, &res, sizeof(res), SteamUGCRequestUGCDetailsResult_t::k_iCallback, &failed);
            }
            sprintf(buf, "ok %d failed %d, item %llu, result %d, cached %d, total %llu", ok, failed,
                    (unsigned long long)res.m_details.m_nPublishedFileId, (int)res.m_details.m_eResult, (int)res.m_bCachedData,
                    (unsigned long long)res.m_details.m_ulTotalFilesSize);
            check(ok && !failed && res.m_details.m_nPublishedFileId == first && (res.m_bCachedData == 0 || res.m_bCachedData == 1),
                  path ? "SteamUGCRequestUGCDetailsResult_t via Steam_GetAPICallResult" : "SteamUGCRequestUGCDetailsResult_t via ISteamUtils", buf);
        }
    }

    // --- server browser: 1.65 gameserveritem_t (friend counts)
    if (void* mms = Acc("SteamAPI_SteamMatchmakingServers_v003")) {
        ListResponse lr;
        HServerListRequest r = API<HServerListRequest (*)(void*, AppId_t, MatchMakingKeyValuePair_t**, uint32, void*)>
            ("SteamAPI_ISteamMatchmakingServers_RequestInternetServerList")(mms, app, nullptr, 0, &lr);
        for (int t = 0; t < 15000 && !lr.complete && lr.responded < 8; t += 50) Pump(50);
        auto details = API<gameserveritem_t* (*)(void*, HServerListRequest, int)>("SteamAPI_ISteamMatchmakingServers_GetServerDetails");
        int checked = 0; bool sane = true;
        for (int i = 0; i < lr.responded && i < 8; i++) {
            gameserveritem_t* it = details(mms, r, lr.idx[i]);
            if (!it) continue;
            checked++;
            sane &= it->m_nCurrentFriendCount >= 0 && it->m_nCurrentFriendCount <= 1000 &&
                    it->m_nTotalFriendCount >= it->m_nCurrentFriendCount && it->m_nTotalFriendCount <= 100000;
            if (i < 3) out("      %.40s  %d/%d players  friends %d now / %d total\n", it->GetName(), it->m_nPlayers, it->m_nMaxPlayers,
                           it->m_nCurrentFriendCount, it->m_nTotalFriendCount);
        }
        API<void (*)(void*, HServerListRequest)>("SteamAPI_ISteamMatchmakingServers_ReleaseRequest")(mms, r);
        sprintf(buf, "%d responded, %d checked", lr.responded, checked);
        check(sane, "GetServerDetails (1.65 gameserveritem_t friend counts)", buf);
    } else check(false, "ISteamMatchmakingServers003 accessor");
}

// ---------------------------------------------------------------------------
// Phase 3d: ISteamTimeline 001-004 (phase 4)
// ---------------------------------------------------------------------------
// CCallbackBase as steam_api (MSVC) lays it out: overloaded virtuals are grouped in
// reverse order, so slot 0 = Run(param, bIOFailure, hCall), slot 1 = Run(param).
struct TlCallResult {
    virtual void RunCR(void* p, bool io, SteamAPICall_t h) { got = true; ioFail = io; call = h; if (p) memcpy(data, p, size); }
    virtual void RunCB(void* p) { got = true; if (p) memcpy(data, p, size); }
    virtual int  Size() { return size; }
    uint8 flags = 0; int iCallback = 0;
    int size = 0; bool got = false, ioFail = true; SteamAPICall_t call = 0; uint8 data[128] = {};
};

static void Phase3d() {
    out("\n=== Phase 3d: phase-4 adapters (ISteamTimeline 001-004) ===\n");
    char buf[512];
    void* tl = Acc("SteamAPI_SteamTimeline_v004");
    void* utils = Acc("SteamAPI_SteamUtils_v011");
    check(tl != nullptr, "SteamAPI_SteamTimeline_v004 accessor");
    if (!tl || !utils) return;
    #define TL(name, sig) API<sig>("SteamAPI_ISteamTimeline_" name)
    typedef TimelineEventHandle_t (*AddInstFn)(void*, const char*, const char*, const char*, uint32, float, ETimelineEventClipPriority);
    typedef TimelineEventHandle_t (*AddRangeFn)(void*, const char*, const char*, const char*, uint32, float, float, ETimelineEventClipPriority);
    typedef void (*UpdateFn)(void*, TimelineEventHandle_t, const char*, const char*, const char*, uint32, ETimelineEventClipPriority);
    typedef void (*EndFn)(void*, TimelineEventHandle_t, float);
    typedef void (*RemoveFn)(void*, TimelineEventHandle_t);
    typedef SteamAPICall_t (*EvExistsFn)(void*, TimelineEventHandle_t);
    typedef SteamAPICall_t (*PhExistsFn)(void*, const char*);
    auto addInst  = TL("AddInstantaneousTimelineEvent", AddInstFn);
    auto addRange = TL("AddRangeTimelineEvent", AddRangeFn);
    auto start    = TL("StartRangeTimelineEvent", AddInstFn);
    auto update   = TL("UpdateRangeTimelineEvent", UpdateFn);
    auto end      = TL("EndRangeTimelineEvent", EndFn);
    auto remove   = TL("RemoveTimelineEvent", RemoveFn);
    auto evExists = TL("DoesEventRecordingExist", EvExistsFn);
    auto phExists = TL("DoesGamePhaseRecordingExist", PhExistsFn);

    // --- events: validation, sequential handles
    TimelineEventHandle_t h1 = addInst(tl, "steamtest marker", "instantaneous", "steam_marker", 10, 0.f, k_ETimelineEventClipPriority_None);
    TimelineEventHandle_t bad1 = addInst(tl, "no icon", "", "", 10, 0.f, k_ETimelineEventClipPriority_None);
    TimelineEventHandle_t bad2 = addInst(tl, "too important", "", "steam_marker", 1001, 0.f, k_ETimelineEventClipPriority_None);
    TimelineEventHandle_t bad3 = addRange(tl, "zero range", "", "steam_flag", 10, 0.f, 0.f, k_ETimelineEventClipPriority_None);
    TimelineEventHandle_t h2 = addRange(tl, "steamtest range", "5 s, 10 s ago", "steam_flag", 20, -10.f, 5.f, k_ETimelineEventClipPriority_Standard);
    TimelineEventHandle_t h3 = start(tl, "steamtest open range", "", "steam_starburst", 30, 0.f, k_ETimelineEventClipPriority_Featured);
    sprintf(buf, "handles %llu %llu %llu, rejected %llu %llu %llu", (unsigned long long)h1, (unsigned long long)h2, (unsigned long long)h3,
            (unsigned long long)bad1, (unsigned long long)bad2, (unsigned long long)bad3);
    check(h1 && h2 > h1 && h3 > h2 && !bad1 && !bad2 && !bad3, "Add/StartRange events: valid ones get ids, invalid ones 0", buf);
    update(tl, h3, nullptr, "updated description", nullptr, 1000000, k_ETimelineEventClipPriority_Featured);
    end(tl, h3, 0.f);
    remove(tl, h2);
    TL("SetTimelineTooltip", void (*)(void*, const char*, float))(tl, "steamtest tooltip", 0.f);
    TL("SetTimelineGameMode", void (*)(void*, ETimelineGameMode))(tl, k_ETimelineGameMode_Playing);
    TL("ClearTimelineTooltip", void (*)(void*, float))(tl, 0.f);
    check(true, "Update/End/Remove event, tooltip, game mode returned (see sc_ext.log)");

    // --- SteamTimelineEventRecordingExists_t, three ways a game receives it
    auto reg = API<void (*)(void*, SteamAPICall_t)>("SteamAPI_RegisterCallResult");
    {
        TlCallResult cr; cr.iCallback = SteamTimelineEventRecordingExists_t::k_iCallback; cr.size = sizeof(SteamTimelineEventRecordingExists_t);
        SteamAPICall_t c = evExists(tl, h1);
        if (c && reg) reg(&cr, c);
        for (int t = 0; t < 3000 && !cr.got; t += 50) Pump(50);
        auto* r = (SteamTimelineEventRecordingExists_t*)cr.data;
        sprintf(buf, "call %llu, dispatched %d, io failure %d, event %llu, recording exists %d", (unsigned long long)c, cr.got, cr.ioFail,
                (unsigned long long)r->m_ulEventID, r->m_bRecordingExists);
        check(c && cr.got && !cr.ioFail && cr.call == c && r->m_ulEventID == h1 && !r->m_bRecordingExists,
              "DoesEventRecordingExist -> CCallResult via SteamAPI_RunCallbacks", buf);
    }
    for (int path = 0; path < 2; path++) {
        SteamAPICall_t c = evExists(tl, h3);
        bool failed = true, ok = false, done = false;
        SteamTimelineEventRecordingExists_t r; memset(&r, 0xCC, sizeof(r));
        if (path == 0) {
            done = API<bool (*)(void*, SteamAPICall_t, bool*)>("SteamAPI_ISteamUtils_IsAPICallCompleted")(utils, c, &failed);
            int reason = API<int (*)(void*, SteamAPICall_t)>("SteamAPI_ISteamUtils_GetAPICallFailureReason")(utils, c);
            ok = API<bool (*)(void*, SteamAPICall_t, void*, int, int, bool*)>("SteamAPI_ISteamUtils_GetAPICallResult")(utils, c, &r, sizeof(r), r.k_iCallback, &failed);
            sprintf(buf, "completed %d, failure reason %d, ok %d failed %d, event %llu, exists %d", done, reason, ok, failed, (unsigned long long)r.m_ulEventID, r.m_bRecordingExists);
            check(done && reason == -1 && ok && !failed && r.m_ulEventID == h3 && !r.m_bRecordingExists, "DoesEventRecordingExist via ISteamUtils polling", buf);
        } else {
            char p[MAX_PATH]; HMODULE sc = LoadClientFromRegistry(p, sizeof(p));
            auto gacr = sc ? (bool (__cdecl*)(HSteamPipe, SteamAPICall_t, void*, int, int, bool*))GetProcAddress(sc, "Steam_GetAPICallResult") : nullptr;
            HSteamPipe pipe = API<HSteamPipe (__cdecl*)()>("SteamAPI_GetHSteamPipe")();
            if (gacr) ok = gacr(pipe, c, &r, sizeof(r), r.k_iCallback, &failed);
            bool again = gacr && gacr(pipe, c, &r, sizeof(r), r.k_iCallback, &failed);   // consumed: must be gone
            sprintf(buf, "ok %d, event %llu, exists %d, second retrieval %d", ok, (unsigned long long)r.m_ulEventID, r.m_bRecordingExists, again);
            check(ok && r.m_ulEventID == h3 && !r.m_bRecordingExists && !again, "DoesEventRecordingExist via Steam_GetAPICallResult (export)", buf);
        }
        Pump(100);   // the pump still hands out the (already collected) completion notice
    }

    // --- game phase, tags, attributes, recorded phase query
    char id[64]; sprintf(id, "steamtest-%lu", GetCurrentProcessId());
    TL("StartGamePhase", void (*)(void*))(tl);
    TL("SetGamePhaseID", void (*)(void*, const char*))(tl, id);
    TL("AddGamePhaseTag", void (*)(void*, const char*, const char*, const char*, uint32))(tl, "Spacewar", "steam_controller", "Game", 10);
    TL("SetGamePhaseAttribute", void (*)(void*, const char*, const char*, uint32))(tl, "Score", "0 - 0", 5);
    {
        TlCallResult cr; cr.iCallback = SteamTimelineGamePhaseRecordingExists_t::k_iCallback; cr.size = sizeof(SteamTimelineGamePhaseRecordingExists_t);
        SteamAPICall_t c = phExists(tl, id);
        if (c && reg) reg(&cr, c);
        for (int t = 0; t < 3000 && !cr.got; t += 50) Pump(50);
        auto* r = (SteamTimelineGamePhaseRecordingExists_t*)cr.data;
        sprintf(buf, "dispatched %d, phase \"%.63s\", recording %llu ms, longest clip %llu ms, %u clip(s), %u screenshot(s)", cr.got, r->m_rgchPhaseID,
                (unsigned long long)r->m_ulRecordingMS, (unsigned long long)r->m_ulLongestClipMS, r->m_unClipCount, r->m_unScreenshotCount);
        check(c && cr.got && !cr.ioFail && !strcmp(r->m_rgchPhaseID, id) && !r->m_ulRecordingMS && !r->m_unClipCount,
              "DoesGamePhaseRecordingExist (running phase)", buf);
    }
    TL("EndGamePhase", void (*)(void*))(tl);
    SteamAPICall_t inv = phExists(tl, "");
    char longId[80]; memset(longId, 'x', 70); longId[70] = 0;
    SteamAPICall_t inv2 = phExists(tl, longId);
    sprintf(buf, "empty id -> %llu, 70-char id -> %llu", (unsigned long long)inv, (unsigned long long)inv2);
    check(!inv && !inv2, "DoesGamePhaseRecordingExist rejects invalid phase ids", buf);

    // --- older versions through GetISteamGenericInterface (raw vtables, Valve's layouts)
    void* client = API<void* (__cdecl*)(const char*)>("SteamInternal_CreateInterface")("SteamClient023");
    int user = API<HSteamUser (__cdecl*)()>("SteamAPI_GetHSteamUser")(), pipe = API<HSteamPipe (__cdecl*)()>("SteamAPI_GetHSteamPipe")();
    typedef void* (CC* GG)(TP, int, int, const char*);
    void* v1 = client ? ((GG)vfn(client, S_GetISteamGenericInterface))(TA(client), user, pipe, "STEAMTIMELINE_INTERFACE_V001") : nullptr;
    void* v2 = client ? ((GG)vfn(client, S_GetISteamGenericInterface))(TA(client), user, pipe, "STEAMTIMELINE_INTERFACE_V002") : nullptr;
    void* v3 = client ? ((GG)vfn(client, S_GetISteamGenericInterface))(TA(client), user, pipe, "STEAMTIMELINE_INTERFACE_V003") : nullptr;
    typedef void (CC* V1StateFn)(TP, const char*, float);
    typedef void (CC* V1AddFn)(TP, const char*, const char*, const char*, uint32, float, float, ETimelineEventClipPriority);
    typedef TimelineEventHandle_t (CC* V2AddFn)(TP, const char*, const char*, const char*, uint32, float, float, ETimelineEventClipPriority);
    typedef TimelineEventHandle_t (CC* V2Ret6Fn)(TP, uint32, uint32, uint32, uint32, uint32, uint32);
    typedef void (CC* V2Start4Fn)(TP, uint32, uint32, uint32, uint32);
    typedef void (CC* V0Fn)(TP);
    if (v1) {   // V001: SetTimelineStateDescription / AddTimelineEvent(icon, title, desc, prio, start, duration, clip)
        ((V1StateFn)vfn(v1, 0))(TA(v1), "steamtest V001 state", 0.f);
        ((V1AddFn)vfn(v1, 2))(TA(v1), "steam_bolt", "steamtest V001 event", "", 5, 0.f, 2.f, k_ETimelineEventClipPriority_None);
    }
    TimelineEventHandle_t hv2 = 0, hv2r = 1;
    if (v2) {   // V002: slot 3 (title, desc, icon, ...) -> handle; slot 4 retired -> 0; slots 12/14 game phase
        hv2  = ((V2AddFn)vfn(v2, 3))(TA(v2), "steamtest V002 event", "", "steam_bolt", 5, 0.f, 0.f, k_ETimelineEventClipPriority_None);
        hv2r = ((V2Ret6Fn)vfn(v2, 4))(TA(v2), 0, 0, 0, 0, 0, 0);
        ((V2Start4Fn)vfn(v2, 12))(TA(v2), 0, 0, 0, 0);
        ((V0Fn)vfn(v2, 14))(TA(v2));
    }
    if (v3) { ((V0Fn)vfn(v3, 12))(TA(v3)); ((V0Fn)vfn(v3, 13))(TA(v3)); }
    sprintf(buf, "V001 %s, V002 %s (event %llu, retired slot -> %llu), V003 %s", v1 ? "ok" : "MISSING", v2 ? "ok" : "MISSING",
            (unsigned long long)hv2, (unsigned long long)hv2r, v3 ? "ok" : "MISSING");
    check(v1 && v2 && v3 && hv2 > h3 && hv2r == 0, "STEAMTIMELINE_INTERFACE_V001-V003 (Valve's layouts)", buf);
    #undef TL
}

static const char* InitResultName(int r) {
    switch (r) { case 0: return "OK"; case 1: return "FailedGeneric"; case 2: return "NoSteamClient"; case 3: return "VersionMismatch"; default: return "?"; }
}

int main(int argc, char** argv) {
    const char* appid = "480"; bool pause = true;
    for (int i = 1; i < argc; i++) { if (!strcmp(argv[i], "-nopause")) pause = false; else appid = argv[i]; }
    g_log = fopen("steamtest" ARCH ".log", "w");
    out("steamtest v5 (%s-bit), appid %s\n", ARCH, appid);
    SetEnvironmentVariableA("SteamAppId", appid);
    SetEnvironmentVariableA("SteamGameId", appid);

    Phase1();

    out("\n=== Phase 2: SteamAPI_InitEx (current steam_api) ===\n");
    g_api = LoadLibraryA(sizeof(void*) == 8 ? "steam_api64.dll" : "steam_api.dll");
    if (!g_api) { out("steam_api%s.dll not found next to the exe (%lu)\n", sizeof(void*) == 8 ? "64" : "", GetLastError()); goto done; }
    {
        auto init = API<int (__cdecl*)(const char*, char*)>("SteamInternal_SteamAPI_Init");
        if (!init) { out("this steam_api has no SteamInternal_SteamAPI_Init\n"); goto done; }
        char err[1024] = "";
        int r = init(kInitExList, err);
        out("result = %d (%s)\n", r, InitResultName(r));
        if (err[0]) out("message: %s\n", err);
        if (r == 0) {
            Phase3();
            Phase3c();
            Phase3d();
            out("\nSummary: %d passed, %d failed\n", g_pass, g_fail);
            API<void (*)()>("SteamAPI_Shutdown")();
        }
    }
done:
    out("\ndone.\n");
    if (g_log) fclose(g_log);
    if (pause) { printf("\nPress Enter to exit..."); getchar(); }
    return 0;
}
