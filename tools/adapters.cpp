// adapters.cpp - newer Steamworks interface versions on the July 2023 steamclient.
//
// Each new interface version is a wrapper object { vtable, real }, where `real` is
// the old client's adapter for the base version (obtained through the original
// resolver).  Unchanged methods use tiny `this`-swapping thunks into the real
// adapter's vtable (signature-agnostic, so struct returns and every calling
// convention detail are preserved).  New/changed methods are implemented here.
//
// Vtable layouts come from iface_tables.h, generated from Valve's SDK headers and
// verified slot-for-slot against the current client's own adapter vtables.

#include <windows.h>
#include <stdint.h>
#include "steam/steam_api.h"
#include "steam/steamnetworkingtypes.h"
#include <stddef.h>
#include "adapters.h"
#include "remoteplay_shared.h"
#include "shared.h"
#include "pbwire.h"
#include "callresults.h"
#include "timeline.h"

struct SlotDef    { short oldSlot; const char* custom; };
struct AdapterDef { const char* version; const char* base; const SlotDef* slots; int count; };
#include "iface_tables.h"
#include "known_old.h"

#if defined(_WIN64)
#define SC_X64 1
#define THIS_PARAMS        void* self_
#define THIS_ARGS(o)       (o)
#define MCONV
#else
#define SC_X64 0
#define THIS_PARAMS        void* self_, void* edx_
#define THIS_ARGS(o)       (o), nullptr
#define MCONV              __fastcall   // == thiscall for the callee-cleanup stack args
#endif

#define VFN(o, i) ((*(void***)(o))[i])

// ---------------------------------------------------------------------------
static ResolveFn         s_resolveOrig;
static CreateInterfaceFn s_createOrig;
static CRITICAL_SECTION  s_lock;

struct Wrap {
    void** vtbl;            // must be first
    void*  real;            // must be second (thunks load it)
    const AdapterDef* def;
    int    hUser, hPipe;
};
static inline Wrap* W(void* p) { return (Wrap*)p; }

// ---------------------------------------------------------------------------
// forwarding thunks: one per old slot index, shared by every adapter
// ---------------------------------------------------------------------------
static const int kMaxSlot = 256;
static BYTE* s_thunkPage;
static void* s_thunks[kMaxSlot];

static bool BuildThunks() {
    s_thunkPage = (BYTE*)VirtualAlloc(nullptr, kMaxSlot * 16, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!s_thunkPage) return false;
    for (int k = 0; k < kMaxSlot; k++) {
        BYTE* p = s_thunkPage + k * 16;
        int32_t disp = k * (int32_t)sizeof(void*);
#if SC_X64
        const BYTE code[] = { 0x48, 0x8B, 0x49, 0x08,   // mov rcx, [rcx+8]   (real)
                              0x48, 0x8B, 0x01,         // mov rax, [rcx]     (vtable)
                              0xFF, 0xA0 };             // jmp [rax+disp32]
#else
        const BYTE code[] = { 0x8B, 0x49, 0x04,         // mov ecx, [ecx+4]   (real)
                              0x8B, 0x01,               // mov eax, [ecx]
                              0xFF, 0xA0 };             // jmp [eax+disp32]
#endif
        CopyMemory(p, code, sizeof(code));
        CopyMemory(p + sizeof(code), &disp, 4);
        for (int i = (int)sizeof(code) + 4; i < 16; i++) p[i] = 0xCC;
        s_thunks[k] = p;
    }
    DWORD old;
    VirtualProtect(s_thunkPage, kMaxSlot * 16, PAGE_EXECUTE_READ, &old);
    FlushInstructionCache(GetCurrentProcess(), s_thunkPage, kMaxSlot * 16);
    return true;
}

// ===========================================================================
// Custom method implementations
// ===========================================================================

// ---- ISteamUtils 010 (1.59+) / 011 -------------------------------------------
// The full-screen gamepad text input cannot be dismissed programmatically by this
// client (its IClientUtils only has DismissFloatingGamepadTextInput) -> capability absent.
static bool MCONV Utils_DismissGamepadTextInput(THIS_PARAMS) {
    (void)self_; return false;
}

static bool OnSteamDeck(void* self_) {
    typedef bool (MCONV *Fn)(THIS_PARAMS);
    return ((Fn)VFN(W(self_)->real, OLD_Utils010_IsSteamRunningOnSteamDeck))(THIS_ARGS(W(self_)->real));
}
// ESteamHardwareType
static int MCONV Utils_IsRunningOnSteamHardware(THIS_PARAMS) {
    return OnSteamDeck(self_) ? 1 /*k_ESteamHardwareTypeSteamDeck*/ : 0 /*None*/;
}
// ESteamHardwareDefaultConfig: per-device defaults; partner-site overrides are a
// server feature the 2023 client never receives, so only the device mapping applies.
static int MCONV Utils_GetSteamHardwareDefaultConfig(THIS_PARAMS) {
    return OnSteamDeck(self_) ? 5 /*k_ESteamHardwareDefaultConfigSteamDeck*/ : 0 /*None*/;
}
static bool MCONV Utils_IsRunningUnderProton(THIS_PARAMS) {
    (void)self_;
    static int cached = -1;
    if (cached < 0) {
        bool wine = GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "wine_get_version") != nullptr;
        WCHAR b[8];
        bool proton = GetEnvironmentVariableW(L"STEAM_COMPAT_DATA_PATH", b, 8) > 0 ||
                      GetEnvironmentVariableW(L"STEAM_COMPAT_CLIENT_INSTALL_PATH", b, 8) > 0;
        cached = (wine && proton) ? 1 : 0;
    }
    return cached == 1;
}

// ---- ISteamInput 007: ESteamControllerPad gained Both / Grip_* ----------------
static void Pulse(void* real, InputHandle_t h, int pad, unsigned short dur) {
    typedef void (MCONV *Fn)(THIS_PARAMS, InputHandle_t, int, unsigned short);
    ((Fn)VFN(real, OLD_Input006_Legacy_TriggerHapticPulse))(THIS_ARGS(real), h, pad, dur);
}
static void MCONV Input_Legacy_TriggerHapticPulse(THIS_PARAMS, InputHandle_t h, ESteamControllerPad pad, unsigned short dur) {
    void* real = W(self_)->real;
    switch ((int)pad) {
    case k_ESteamControllerPad_Left: case k_ESteamControllerPad_Right: Pulse(real, h, pad, dur); break;
    case k_ESteamControllerPad_Both: Pulse(real, h, k_ESteamControllerPad_Left, dur); Pulse(real, h, k_ESteamControllerPad_Right, dur); break;
    default: break;   // grip actuators: no 2023-era device has them (capability absent)
    }
}
static void RepPulse(void* real, InputHandle_t h, int pad, unsigned short a, unsigned short b, unsigned short c, unsigned int f) {
    typedef void (MCONV *Fn)(THIS_PARAMS, InputHandle_t, int, unsigned short, unsigned short, unsigned short, unsigned int);
    ((Fn)VFN(real, OLD_Input006_Legacy_TriggerRepeatedHapticPulse))(THIS_ARGS(real), h, pad, a, b, c, f);
}
static void MCONV Input_Legacy_TriggerRepeatedHapticPulse(THIS_PARAMS, InputHandle_t h, ESteamControllerPad pad,
        unsigned short on, unsigned short off, unsigned short rep, unsigned int flags) {
    void* real = W(self_)->real;
    switch ((int)pad) {
    case k_ESteamControllerPad_Left: case k_ESteamControllerPad_Right: RepPulse(real, h, pad, on, off, rep, flags); break;
    case k_ESteamControllerPad_Both:
        RepPulse(real, h, k_ESteamControllerPad_Left, on, off, rep, flags);
        RepPulse(real, h, k_ESteamControllerPad_Right, on, off, rep, flags); break;
    default: break;
    }
}

// ---- ISteamNetworkingSockets 013: SendMessages(..., bDeleteFailedMessages) ----
// 012 always takes ownership of every message.  013 with bDeleteFailedMessages=false
// must leave failed / not-attempted messages alive in the caller's array and null
// out the queued ones.  We intercept each message's m_pfnRelease for the duration
// of ownership: releases during the send are deferred, then failed messages are
// handed back and queued ones keep a release hook that chains to the original.
typedef void (*ReleaseFn)(SteamNetworkingMessage_t*);
struct RelEntry { SteamNetworkingMessage_t* msg; ReleaseFn orig; };
static RelEntry* s_rel; static int s_relCap, s_relCount;
static CRITICAL_SECTION s_relLock;
static DWORD s_tlsBatch = TLS_OUT_OF_INDEXES;
struct Batch { SteamNetworkingMessage_t** deferred; int n, cap; };

static void RelPut(SteamNetworkingMessage_t* m, ReleaseFn f) {
    EnterCriticalSection(&s_relLock);
    if (s_relCount == s_relCap) {
        int nc = s_relCap ? s_relCap * 2 : 256;
        RelEntry* n = (RelEntry*)HeapAlloc(GetProcessHeap(), 0, nc * sizeof(RelEntry));
        if (s_rel) { CopyMemory(n, s_rel, s_relCount * sizeof(RelEntry)); HeapFree(GetProcessHeap(), 0, s_rel); }
        s_rel = n; s_relCap = nc;
    }
    s_rel[s_relCount++] = { m, f };
    LeaveCriticalSection(&s_relLock);
}
static ReleaseFn RelTake(SteamNetworkingMessage_t* m) {
    ReleaseFn f = nullptr;
    EnterCriticalSection(&s_relLock);
    for (int i = s_relCount - 1; i >= 0; i--)
        if (s_rel[i].msg == m) { f = s_rel[i].orig; s_rel[i] = s_rel[--s_relCount]; break; }
    LeaveCriticalSection(&s_relLock);
    return f;
}
static void InterceptRelease(SteamNetworkingMessage_t* m) {
    Batch* b = s_tlsBatch != TLS_OUT_OF_INDEXES ? (Batch*)TlsGetValue(s_tlsBatch) : nullptr;
    if (b && b->n < b->cap) { b->deferred[b->n++] = m; return; }   // released inside our SendMessages: decide later
    ReleaseFn f = RelTake(m);
    if (f) { m->m_pfnRelease = f; f(m); }
}

static void OldSendMessages(void* real, int n, SteamNetworkingMessage_t** msgs, int64* out) {
    typedef void (MCONV *Fn)(THIS_PARAMS, int, SteamNetworkingMessage_t* const*, int64*);
    ((Fn)VFN(real, OLD_NetSockets012_SendMessages))(THIS_ARGS(real), n, msgs, out);
}

static void MCONV NS_SendMessages(THIS_PARAMS, int n, SteamNetworkingMessage_t** msgs, int64* out, bool bDeleteFailed) {
    void* real = W(self_)->real;
    if (bDeleteFailed || n <= 0 || !msgs) { OldSendMessages(real, n, msgs, out); return; }

    HANDLE heap = GetProcessHeap();
    int64* res = out ? out : (int64*)HeapAlloc(heap, HEAP_ZERO_MEMORY, n * sizeof(int64));
    Batch b; b.n = 0; b.cap = n; b.deferred = (SteamNetworkingMessage_t**)HeapAlloc(heap, 0, n * sizeof(void*));
    if (!res || !b.deferred) { OldSendMessages(real, n, msgs, out); return; }

    for (int i = 0; i < n; i++) {
        SteamNetworkingMessage_t* m = msgs[i];
        if (m && m->m_pfnRelease != InterceptRelease) { RelPut(m, m->m_pfnRelease); m->m_pfnRelease = InterceptRelease; }
    }
    TlsSetValue(s_tlsBatch, &b);
    OldSendMessages(real, n, msgs, res);
    TlsSetValue(s_tlsBatch, nullptr);

    for (int i = 0; i < n; i++) {
        SteamNetworkingMessage_t* m = msgs[i];
        if (!m) continue;
        bool released = false;
        for (int j = 0; j < b.n; j++) if (b.deferred[j] == m) { released = true; break; }
        if (res[i] > 0) {                       // queued: library owns it
            msgs[i] = nullptr;
            if (released) { ReleaseFn f = RelTake(m); if (f) { m->m_pfnRelease = f; f(m); } }
        } else {                                // failed / not attempted: hand back to caller
            ReleaseFn f = RelTake(m);
            if (f) m->m_pfnRelease = f;
        }
    }
    HeapFree(heap, 0, b.deferred);
    if (!out) HeapFree(heap, 0, res);
}

// ---- ISteamMatchmakingServers 003 ----------------------------------------------
// friends' current game servers (shared by ServerFriends' fallback and the
// gameserveritem_t friend counts); refreshed at most once per second
struct FriendPlay { uint64 id; uint32 ip; uint16 gport, qport; };
static FriendPlay s_fp[512]; static int s_fpN; static DWORD s_fpTick; static bool s_fpValid;

static void* OldFriends(int hUser, int hPipe) { return s_resolveOrig(hUser, hPipe, "SteamFriends017", "Friends"); }
static void RefreshFriendPlay(int hUser, int hPipe) {
    DWORD now = GetTickCount();
    if (s_fpValid && now - s_fpTick < 1000) return;
    void* fr = OldFriends(hUser, hPipe);
    if (!fr) return;
    typedef int  (MCONV *CountFn)(THIS_PARAMS, int);
    typedef void*(MCONV *ByIdxFn)(THIS_PARAMS, uint64* ret, int, int);
    typedef bool (MCONV *GameFn)(THIS_PARAMS, uint64, FriendGameInfo_t*);
    int n = ((CountFn)VFN(fr, OLD_Friends017_GetFriendCount))(THIS_ARGS(fr), k_EFriendFlagImmediate), m = 0;
    for (int i = 0; i < n && m < 512; i++) {
        uint64 id = 0;
        ((ByIdxFn)VFN(fr, OLD_Friends017_GetFriendByIndex))(THIS_ARGS(fr), &id, i, k_EFriendFlagImmediate);
        FriendGameInfo_t gi; ZeroMemory((void*)&gi, sizeof(gi));
        bool playing = ((GameFn)VFN(fr, OLD_Friends017_GetFriendGamePlayed))(THIS_ARGS(fr), id, &gi);
        s_fp[m].id = id;
        s_fp[m].ip = playing ? gi.m_unGameIP : 0; s_fp[m].gport = gi.m_usGamePort; s_fp[m].qport = gi.m_usQueryPort;
        m++;
    }
    s_fpN = m; s_fpTick = now; s_fpValid = true;
}
static bool FriendOnServer(const FriendPlay& f, uint32 ip, uint16 port) {
    return f.ip && f.ip == ip && (!port || f.gport == port || f.qport == port);
}

// Friend counts the master server sends with each server (CMsgGMSClientServerQueryResponse
// .Server friends_count = 34 / friends_count_connected = 35), captured from the raw
// response in the game process (the 2023 proto has no such fields, so the client
// itself drops them).
struct GmsCount { uint32 ip; uint16 port; uint16 used; uint32 total, connected; };
static const int kGms = 4096;
static GmsCount s_gms[kGms];
static void* s_gmsVt;
static int GmsSlot(uint32 ip, uint16 port, bool create) {
    uint32 h = (ip * 2654435761u) ^ (port * 40503u);
    for (int k = 0; k < kGms; k++) {
        int i = (int)((h + k) & (kGms - 1));
        if (s_gms[i].used && s_gms[i].ip == ip && s_gms[i].port == port) return i;
        if (!s_gms[i].used) {
            if (!create) return -1;
            s_gms[i].used = 1; s_gms[i].ip = ip; s_gms[i].port = port; return i;
        }
    }
    return create ? (int)(h & (kGms - 1)) : -1;
}
void AdaptersSetGmsVtable(void* vt) { s_gmsVt = vt; }
void AdaptersParseObserve(void* msg, const void* data, int size) {
    if (!s_gmsVt || !msg || *(void**)msg != s_gmsVt || size <= 0) return;
    PbR r = { (const uint8_t*)data, (const uint8_t*)data + size, true };
    PbField f; int servers = 0, withFriends = 0;
    while (PbRNext(r, f)) {
        if (f.num != 1 || f.wt != 2) continue;                    // repeated Server servers = 1
        PbR s = PbSub(f); PbField g;
        uint32 ip = 0, qport = 0, gport = 0, total = 0, conn = 0; bool has = false;
        while (PbRNext(s, g)) {
            switch (g.num) {
            case 1: if (!ip) ip = (uint32)g.v; break;                 // deprecated_server_ip
            case 2: qport = (uint32)g.v; break;
            case 4: if (g.wt == 2) { PbR a = PbSub(g); PbField h; while (PbRNext(a, h)) if (h.num == 1) ip = (uint32)h.v; } break;
            case 9: gport = (uint32)g.v; break;
            case 34: total = (uint32)g.v; has = true; break;
            case 35: conn = (uint32)g.v; has = true; break;
            }
        }
        servers++;
        if (!has || !ip) continue;
        withFriends++;
        EnterCriticalSection(&s_lock);
        for (int k = 0; k < 2; k++) {
            uint16 port = (uint16)(k ? gport : qport);
            if (!port) continue;
            int i = GmsSlot(ip, port, true);
            s_gms[i].total = total; s_gms[i].connected = conn;
        }
        LeaveCriticalSection(&s_lock);
    }
    static volatile LONG logged;
    if (!InterlockedExchange(&logged, 1)) Log("mms: master server list: %d servers, %d with friend counts", servers, withFriends);
}

static void FillFriendCounts(gameserveritem_t* it, int hUser, int hPipe) {
    uint32 ip = it->m_NetAdr.GetIP();
    uint16 q = it->m_NetAdr.GetQueryPort(), g = it->m_NetAdr.GetConnectionPort();
    EnterCriticalSection(&s_lock);
    int i = GmsSlot(ip, q, false);
    if (i < 0) i = GmsSlot(ip, g, false);
    bool fromGms = i >= 0;
    if (fromGms) { it->m_nTotalFriendCount = (int)s_gms[i].total; it->m_nCurrentFriendCount = (int)s_gms[i].connected; }
    LeaveCriticalSection(&s_lock);
    if (fromGms) return;
    // not from a master-server list (ping / favorites / LAN): count friends on it now
    RefreshFriendPlay(hUser, hPipe);
    int c = 0;
    for (int k = 0; k < s_fpN; k++) if (FriendOnServer(s_fp[k], ip, g) || FriendOnServer(s_fp[k], ip, q)) c++;
    it->m_nCurrentFriendCount = c;
    it->m_nTotalFriendCount = c;
}

static const size_t kSrvItemOld = offsetof(gameserveritem_t, m_nCurrentFriendCount);   // 1.57 size (372)
static_assert(offsetof(gameserveritem_t, m_nCurrentFriendCount) == 372 && sizeof(gameserveritem_t) == 380, "gameserveritem_t");

// GetServerDetails: a stable 1.65 gameserveritem_t per (request, server) until ReleaseRequest
struct SrvCopies { HServerListRequest h; gameserveritem_t** v; int cap; };
static SrvCopies s_srv[64];
static gameserveritem_t* SrvCopy(HServerListRequest h, int i) {
    if (i < 0 || i > 1000000) return nullptr;
    SrvCopies* sc = nullptr; SrvCopies* freeSlot = nullptr;
    for (SrvCopies& c : s_srv) { if (c.h == h && h) { sc = &c; break; } if (!c.h && !freeSlot) freeSlot = &c; }
    if (!sc) { if (!freeSlot) return nullptr; sc = freeSlot; sc->h = h; sc->v = nullptr; sc->cap = 0; }
    HANDLE heap = GetProcessHeap();
    if (i >= sc->cap) {
        int nc = sc->cap ? sc->cap : 64; while (nc <= i) nc *= 2;
        void* nv = sc->v ? HeapReAlloc(heap, HEAP_ZERO_MEMORY, sc->v, nc * sizeof(void*)) : HeapAlloc(heap, HEAP_ZERO_MEMORY, nc * sizeof(void*));
        if (!nv) return nullptr;
        sc->v = (gameserveritem_t**)nv; sc->cap = nc;
    }
    if (!sc->v[i]) sc->v[i] = (gameserveritem_t*)HeapAlloc(heap, HEAP_ZERO_MEMORY, sizeof(gameserveritem_t));
    return sc->v[i];
}
static gameserveritem_t* MCONV MMS_GetServerDetails(THIS_PARAMS, HServerListRequest h, int i) {
    Wrap* w = W(self_); void* real = w->real;
    typedef gameserveritem_t* (MCONV *Fn)(THIS_PARAMS, HServerListRequest, int);
    gameserveritem_t* old = ((Fn)VFN(real, OLD_MMS002_GetServerDetails))(THIS_ARGS(real), h, i);
    if (!old) return nullptr;
    EnterCriticalSection(&s_lock);
    gameserveritem_t* c = SrvCopy(h, i);
    LeaveCriticalSection(&s_lock);
    if (!c) return old;                              // (cannot happen in practice)
    CopyMemory((void*)c, old, kSrvItemOld);
    FillFriendCounts(c, w->hUser, w->hPipe);
    return c;
}
static void MCONV MMS_ReleaseRequest(THIS_PARAMS, HServerListRequest h) {
    void* real = W(self_)->real;
    typedef void (MCONV *Fn)(THIS_PARAMS, HServerListRequest);
    ((Fn)VFN(real, OLD_MMS002_ReleaseRequest))(THIS_ARGS(real), h);
    EnterCriticalSection(&s_lock);
    for (SrvCopies& c : s_srv) if (c.h == h && h) {
        for (int i = 0; i < c.cap; i++) if (c.v[i]) HeapFree(GetProcessHeap(), 0, c.v[i]);
        if (c.v) HeapFree(GetProcessHeap(), 0, c.v);
        c.h = nullptr; c.v = nullptr; c.cap = 0;
    }
    LeaveCriticalSection(&s_lock);
}

// PingServer: the old client calls ISteamMatchmakingPingResponse::ServerResponded with
// its 372-byte item; a proxy response object hands the game a 1.65 item instead.
struct PingProxy { void** vtbl; void* game; HServerQuery h; int hUser, hPipe; volatile LONG done; gameserveritem_t item; };
static PingProxy* s_ping[64]; static int s_pingN;
static void PingRelease(PingProxy* p) {             // under s_lock
    for (int i = 0; i < s_pingN; i++) if (s_ping[i] == p) { s_ping[i] = s_ping[--s_pingN]; break; }
}
static void MCONV PP_Responded(THIS_PARAMS, gameserveritem_t* srv) {
    PingProxy* p = (PingProxy*)self_;
    CopyMemory((void*)&p->item, srv, kSrvItemOld);
    FillFriendCounts(&p->item, p->hUser, p->hPipe);
    void* g = p->game;
    typedef void (MCONV *Fn)(THIS_PARAMS, gameserveritem_t*);
    InterlockedExchange(&p->done, 1);
    ((Fn)VFN(g, 0))(THIS_ARGS(g), &p->item);
}
static void MCONV PP_Failed(THIS_PARAMS) {
    PingProxy* p = (PingProxy*)self_;
    void* g = p->game;
    InterlockedExchange(&p->done, 1);
    typedef void (MCONV *Fn)(THIS_PARAMS);
    ((Fn)VFN(g, 1))(THIS_ARGS(g));
}
static void* s_ppVtbl[2] = { (void*)PP_Responded, (void*)PP_Failed };

static HServerQuery MCONV MMS_PingServer(THIS_PARAMS, uint32 ip, uint16 port, void* resp) {
    Wrap* w = W(self_); void* real = w->real;
    PingProxy* p = (PingProxy*)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(PingProxy));
    typedef HServerQuery (MCONV *Fn)(THIS_PARAMS, uint32, uint16, void*);
    if (!p) return ((Fn)VFN(real, OLD_MMS002_PingServer))(THIS_ARGS(real), ip, port, resp);
    p->vtbl = s_ppVtbl; p->game = resp; p->hUser = w->hUser; p->hPipe = w->hPipe;
    EnterCriticalSection(&s_lock);
    // free proxies whose query finished (the old client never touches them again)
    for (int i = 0; i < s_pingN; ) { if (s_ping[i]->done) { HeapFree(GetProcessHeap(), 0, s_ping[i]); s_ping[i] = s_ping[--s_pingN]; } else i++; }
    bool tracked = s_pingN < 64;
    if (tracked) s_ping[s_pingN++] = p;
    LeaveCriticalSection(&s_lock);
    HServerQuery h = ((Fn)VFN(real, OLD_MMS002_PingServer))(THIS_ARGS(real), ip, port, p);
    p->h = h;
    if (!h) { EnterCriticalSection(&s_lock); PingRelease(p); LeaveCriticalSection(&s_lock); HeapFree(GetProcessHeap(), 0, p); }
    return h;
}

// ServerFriends: Valve answers it with the GameServers.FriendsQuery service (friends who
// have played on the server, and whether they are on it now).  Sent through the old
// client's ISteamUnifiedMessages; if the service is unavailable the friends list is
// scanned for friends currently on the server.
struct SFQuery { HServerQuery h; int hUser, hPipe; uint32 ip; uint16 port; void* resp; uint64 um; DWORD t0; AppId_t app; };
static const int kMaxSF = 64;
static SFQuery s_sf[kMaxSF]; static int s_sfCount;
static volatile LONG s_sfNext = 0x40000000;

static HServerQuery MCONV MMS_ServerFriends(THIS_PARAMS, uint32 ip, uint16 port, void* resp) {
    Wrap* w = W(self_);
    HServerQuery h = (HServerQuery)InterlockedIncrement(&s_sfNext);
    EnterCriticalSection(&s_lock);
    bool ok = s_sfCount < kMaxSF;
    if (ok) { SFQuery q = {}; q.h = h; q.hUser = w->hUser; q.hPipe = w->hPipe; q.ip = ip; q.port = port; q.resp = resp; s_sf[s_sfCount++] = q; }
    LeaveCriticalSection(&s_lock);
    return ok ? h : 0;
}
static void MCONV MMS_CancelServerQuery(THIS_PARAMS, HServerQuery h) {
    bool ours = false; uint64 um = 0; int hUser = 0, hPipe = 0;
    EnterCriticalSection(&s_lock);
    for (int i = 0; i < s_sfCount; i++) if (s_sf[i].h == h) { um = s_sf[i].um; hUser = s_sf[i].hUser; hPipe = s_sf[i].hPipe; s_sf[i] = s_sf[--s_sfCount]; ours = true; break; }
    LeaveCriticalSection(&s_lock);
    if (ours) {
        if (um) if (void* u = s_resolveOrig(hUser, hPipe, "STEAMUNIFIEDMESSAGES_INTERFACE_VERSION001", nullptr)) {
            typedef bool (MCONV *RelFn)(THIS_PARAMS, uint64);
            ((RelFn)VFN(u, 3))(THIS_ARGS(u), um);
        }
        return;
    }
    if (h >= 0x40000000) return;
    void* real = W(self_)->real;
    typedef void (MCONV *Fn)(THIS_PARAMS, HServerQuery);
    ((Fn)VFN(real, OLD_MMS002_CancelServerQuery))(THIS_ARGS(real), h);
    EnterCriticalSection(&s_lock);                    // a cancelled ping never calls back
    for (int i = 0; i < s_pingN; i++) if (s_ping[i]->h == h) { s_ping[i]->done = 1; break; }
    LeaveCriticalSection(&s_lock);
}

// ISteamMatchmakingServerFriendsResponse (game object, MSVC ABI)
static void SF_AddFriend(void* r, uint64 id, const char* name, bool connected) {
    typedef void (MCONV *Fn)(THIS_PARAMS, uint64, const char*, bool);
    ((Fn)VFN(r, 0))(THIS_ARGS(r), id, name, connected);
}
static void SF_Call0(void* r, int slot) {
    typedef void (MCONV *Fn)(THIS_PARAMS);
    ((Fn)VFN(r, slot))(THIS_ARGS(r));
}
static const char* FriendName(void* fr, uint64 id) {
    typedef const char* (MCONV *NameFn)(THIS_PARAMS, uint64);
    const char* n = fr ? ((NameFn)VFN(fr, OLD_Friends017_GetFriendPersonaName))(THIS_ARGS(fr), id) : nullptr;
    return n ? n : "";
}
static void ServerFriendsLocal(const SFQuery& q) {
    s_fpValid = false;
    RefreshFriendPlay(q.hUser, q.hPipe);
    void* fr = OldFriends(q.hUser, q.hPipe);
    if (!fr) { SF_Call0(q.resp, 1 /*FriendsFailedToRespond*/); return; }
    for (int i = 0; i < s_fpN; i++)
        if (FriendOnServer(s_fp[i], q.ip, q.port)) SF_AddFriend(q.resp, s_fp[i].id, FriendName(fr, s_fp[i].id), true);
    SF_Call0(q.resp, 2 /*FriendsRefreshComplete*/);
}
static bool ServerFriendsSend(SFQuery& q) {
    void* u = s_resolveOrig(q.hUser, q.hPipe, "STEAMUNIFIEDMESSAGES_INTERFACE_VERSION001", nullptr);
    if (!u) return false;
    s_fpValid = false;
    RefreshFriendPlay(q.hUser, q.hPipe);
    void* ut = s_resolveOrig(q.hUser, q.hPipe, "SteamUtils010", "Utils");
    typedef uint32 (MCONV *AppFn)(THIS_PARAMS);
    q.app = ut ? ((AppFn)VFN(ut, OLD_Utils010_GetAppID))(THIS_ARGS(ut)) : 0;
    // CGameServers_FriendsQuery_Request { repeated Server servers = 1 { server_ip = 1; server_port = 2; }
    //                                     repeated fixed64 friends = 2; uint32 app_id = 3; }
    uint8 sv[16]; PbW s = { sv, 0, sizeof(sv) };
    PbWTagVarint(s, 1, q.ip); PbWTagVarint(s, 2, q.port);
    uint32 cap = 32 + 9 * (uint32)s_fpN;
    uint8* buf = (uint8*)HeapAlloc(GetProcessHeap(), 0, cap);
    if (!buf) return false;
    PbW w = { buf, 0, cap };
    PbWTagBytes(w, 1, sv, s.n);
    for (int i = 0; i < s_fpN; i++) PbWTagFixed64(w, 2, s_fp[i].id);
    if (q.app) PbWTagVarint(w, 3, q.app);
    typedef uint64 (MCONV *SendFn)(THIS_PARAMS, const char*, const void*, uint32, uint64);
    q.um = ((SendFn)VFN(u, 0))(THIS_ARGS(u), "GameServers.FriendsQuery#1", buf, w.n, (uint64)q.h);
    HeapFree(GetProcessHeap(), 0, buf);
    q.t0 = GetTickCount();
    return q.um != 0;
}
// 1 done, 0 still waiting
static int ServerFriendsPoll(SFQuery& q) {
    void* u = s_resolveOrig(q.hUser, q.hPipe, "STEAMUNIFIEDMESSAGES_INTERFACE_VERSION001", nullptr);
    if (!u) { ServerFriendsLocal(q); return 1; }
    typedef bool (MCONV *InfoFn)(THIS_PARAMS, uint64, uint32*, EResult*);
    typedef bool (MCONV *DataFn)(THIS_PARAMS, uint64, void*, uint32, bool);
    typedef bool (MCONV *RelFn)(THIS_PARAMS, uint64);
    uint32 size = 0; EResult res = k_EResultFail;
    if (!((InfoFn)VFN(u, 1))(THIS_ARGS(u), q.um, &size, &res)) {
        if (GetTickCount() - q.t0 < 15000) return 0;
        ((RelFn)VFN(u, 3))(THIS_ARGS(u), q.um);
        Log("mms: GameServers.FriendsQuery timed out - using the friends list");
        ServerFriendsLocal(q); return 1;
    }
    if (res != k_EResultOK) {
        ((RelFn)VFN(u, 3))(THIS_ARGS(u), q.um);
        Log("mms: GameServers.FriendsQuery failed (EResult %d) - using the friends list", (int)res);
        ServerFriendsLocal(q); return 1;
    }
    // an empty response body is a valid answer: no friend has played on this server
    uint8* buf = size ? (uint8*)HeapAlloc(GetProcessHeap(), 0, size) : nullptr;
    bool got = size ? (buf && ((DataFn)VFN(u, 2))(THIS_ARGS(u), q.um, buf, size, true)) : true;
    if (!size) ((RelFn)VFN(u, 3))(THIS_ARGS(u), q.um);
    if (!got) {
        Log("mms: GameServers.FriendsQuery response unreadable (%u bytes) - using the friends list", size);
        if (buf) HeapFree(GetProcessHeap(), 0, buf);
        ServerFriendsLocal(q); return 1;
    }
    void* fr = OldFriends(q.hUser, q.hPipe);
    int n = 0;
    PbR r = { buf, buf + size, true }; PbField f;
    while (PbRNext(r, f)) {
        if (f.num != 1 || f.wt != 2) continue;             // Server
        PbR s = PbSub(f); PbField g;
        while (PbRNext(s, g)) {
            if (g.num != 1 || g.wt != 2) continue;         // Friend
            PbR fr2 = PbSub(g); PbField h; uint64 id = 0; uint32 cur = 0;
            while (PbRNext(fr2, h)) { if (h.num == 1) id = h.v; else if (h.num == 3) cur = (uint32)h.v; }
            if (id) { SF_AddFriend(q.resp, id, FriendName(fr, id), cur != 0); n++; }
        }
    }
    if (buf) HeapFree(GetProcessHeap(), 0, buf);
    Log("mms: GameServers.FriendsQuery: %d friend(s) have played on the server", n);
    SF_Call0(q.resp, 2 /*FriendsRefreshComplete*/);
    return 1;
}

// called from the game's callback pump (Steam_BGetCallback)
void AdaptersPump(int hPipe) {
    TimelinePump();
    if (!s_sfCount) return;
    for (int i = 0; ; i++) {
        SFQuery q; bool have = false;
        EnterCriticalSection(&s_lock);
        if (i < s_sfCount && s_sf[i].hPipe == hPipe) { q = s_sf[i]; have = true; }
        bool more = i < s_sfCount;
        LeaveCriticalSection(&s_lock);
        if (!more) break;
        if (!have) continue;
        int done;
        if (!q.um) {
            if (ServerFriendsSend(q)) {
                EnterCriticalSection(&s_lock);
                for (int k = 0; k < s_sfCount; k++) if (s_sf[k].h == q.h) { s_sf[k].um = q.um; s_sf[k].t0 = q.t0; s_sf[k].app = q.app; }
                LeaveCriticalSection(&s_lock);
                continue;
            }
            ServerFriendsLocal(q); done = 1;
        } else done = ServerFriendsPoll(q);
        if (!done) continue;
        EnterCriticalSection(&s_lock);
        for (int k = 0; k < s_sfCount; k++) if (s_sf[k].h == q.h) { s_sf[k] = s_sf[--s_sfCount]; break; }
        LeaveCriticalSection(&s_lock);
        i--;
    }
}

// ===========================================================================
// ISteamApps 008 (SDK 1.60+) / 009
// ===========================================================================
// The old CAdapterSteamApps008 is { vtable, IClientApps*, ?, IClientAppManager* }
// (same on x86 and x64).  Internal slot numbers below are verified against the
// method names carried by the IClientApps/IClientAppManager IPC proxies (x86+x64).
#define ICA_GetAppDataSection            5   // int  (AppId_t, int eSection, uint8* buf, int cb, bool bSharedKVSymbols)
#define ICAM_SetAppConfigValue          21   // bool (AppId_t, const char* key, const char* value)
#define ICAM_BHasCachedBetaPassword     36   // bool (AppId_t, const char* beta)
#define ICAM_GetActiveBeta              37   // bool (AppId_t, char* buf, int cb)
#define ICAM_BHasLocalContentServer     59   // bool ()
#define ICAM_GetLibraryFolderPath       75   // int  (int folder, char* buf, int cb)
#define ICAM_GetAppLibraryFolder        81   // int  (AppId_t)
static const int k_EAppInfoSectionDepots = 7;

static void* ClientApps(void* real)      { return ((void**)real)[1]; }
static void* ClientAppManager(void* real) { return ((void**)real)[3]; }

// The process' CGameID global, as the old adapters themselves read it: their
// app-scoped methods load it and mask the AppID with
//   x86  A1 <abs32>        25 FF FF FF 00   (mov eax,[g]; and eax,0xFFFFFF)
//   x64  8B 15 <rel32>     81 E2 FF FF FF 00 (mov edx,[rip+g]; and edx,0xFFFFFF)
static const uint32* volatile s_gameIdLow;
static const uint32* FindGameIdGlobal(const BYTE* c) {
    for (int i = 0; i < 0x30; i++) {
#if SC_X64
        if (c[i] == 0x8B && c[i + 1] == 0x15 && c[i + 6] == 0x81 && c[i + 7] == 0xE2 &&
            c[i + 8] == 0xFF && c[i + 9] == 0xFF && c[i + 10] == 0xFF && c[i + 11] == 0x00) {
            int32_t d; CopyMemory(&d, c + i + 2, 4); return (const uint32*)(c + i + 6 + d);
        }
#else
        if (c[i] == 0xA1 && c[i + 5] == 0x25 && c[i + 6] == 0xFF && c[i + 7] == 0xFF && c[i + 8] == 0xFF && c[i + 9] == 0x00) {
            uint32_t a; CopyMemory(&a, c + i + 1, 4); return (const uint32*)(uintptr_t)a;
        }
#endif
    }
    return nullptr;
}
// `fn` = an old adapter method known to read the game ID
static AppId_t CurrentAppIDFrom(const void* fn) {
    if (!s_gameIdLow) {
        s_gameIdLow = FindGameIdGlobal((const BYTE*)fn);
        if (!s_gameIdLow) { Log("could not locate the game ID"); return 0; }
    }
    return *s_gameIdLow & 0xFFFFFF;
}
static AppId_t CurrentAppID(void* realApps) { return CurrentAppIDFrom(VFN(realApps, OLD_Apps008_GetDLCCount)); }

static int StrEq(const char* a, const char* b) { return lstrcmpA(a ? a : "", b ? b : "") == 0; }
static void StrCopy(char* d, int cch, const char* s) { if (d && cch > 0) lstrcpynA(d, s ? s : "", cch); }
static int Atoi(const char* s) {
    int n = 0, neg = 0;
    while (*s == ' ' || *s == '\t') s++;
    if (*s == '-') { neg = 1; s++; } else if (*s == '+') s++;
    while (*s >= '0' && *s <= '9') n = n * 10 + (*s++ - '0');
    return neg ? -n : n;
}

// ---- binary KeyValues (KeyValues::WriteAsBinary, no shared symbols) --------
struct Kv { const BYTE* p; const BYTE* e; bool ok; };
static const char* KvCStr(Kv& k) {
    const BYTE* s = k.p;
    while (k.p < k.e && *k.p) k.p++;
    if (k.p >= k.e) { k.ok = false; return ""; }
    k.p++; return (const char*)s;
}
static bool KvNeed(Kv& k, int n) { if (k.e - k.p < n) { k.ok = false; return false; } return true; }
static void KvSkipList(Kv& k, int depth);
// read one value of `type`; returns its integer value, sets *str for strings
static int KvValue(Kv& k, int type, const char** str, int depth) {
    *str = nullptr; int v = 0;
    switch (type) {
    case 0: KvSkipList(k, depth + 1); break;
    case 1: *str = KvCStr(k); v = Atoi(*str); break;
    case 2: case 3: case 6: if (KvNeed(k, 4)) { CopyMemory(&v, k.p, 4); k.p += 4; } break;
    case 4: case 7: case 10: if (KvNeed(k, 8)) { CopyMemory(&v, k.p, 4); k.p += 8; } break;
    case 5: { int n = 0; if (KvNeed(k, 4)) { CopyMemory(&n, k.p, 4); k.p += 4; }
              if (n < 0 || !KvNeed(k, n * 2)) k.ok = false; else k.p += n * 2; break; }
    case 9: { int n = 0; if (KvNeed(k, 4)) { CopyMemory(&n, k.p, 4); k.p += 4; }
              if (n < 0 || !KvNeed(k, n)) k.ok = false; else k.p += n; break; }
    default: k.ok = false;
    }
    return v;
}
static void KvSkipList(Kv& k, int depth) {
    if (depth > 64) { k.ok = false; return; }
    while (k.ok && KvNeed(k, 1)) {
        int t = *k.p++;
        if (t == 8) return;
        KvCStr(k);
        const char* s; KvValue(k, t, &s, depth);
    }
}

struct BetaInfo { char name[128]; char desc[256]; uint32 buildid, timeupdated; bool pwd, lcs; };
struct BetaList { BetaInfo* b; int n, cap; int privateBranches; BYTE* raw; };
static void FreeBetas(BetaList& l) {
    if (l.b) HeapFree(GetProcessHeap(), 0, l.b);
    if (l.raw) HeapFree(GetProcessHeap(), 0, l.raw);
    ZeroMemory(&l, sizeof(l));
}

static void KvBranch(Kv& k, BetaInfo& bi) {
    while (k.ok && KvNeed(k, 1)) {
        int t = *k.p++;
        if (t == 8) return;
        const char* key = KvCStr(k); const char* s;
        int v = KvValue(k, t, &s, 2);
        if      (lstrcmpiA(key, "buildid") == 0)     bi.buildid = (uint32)v;
        else if (lstrcmpiA(key, "timeupdated") == 0) bi.timeupdated = (uint32)v;
        else if (lstrcmpiA(key, "pwdrequired") == 0) bi.pwd = v != 0;
        else if (lstrcmpiA(key, "lcsrequired") == 0) bi.lcs = v != 0;
        else if (lstrcmpiA(key, "description") == 0) StrCopy(bi.desc, sizeof(bi.desc), s);
    }
}

// The app's beta branches, from its PICS "depots" section ("branches" subkey):
// the same data the current client's GetNumBetas/GetBetaInfo read.
static bool LoadBetas(void* real, AppId_t app, BetaList& out) {
    ZeroMemory(&out, sizeof(out));
    if (!app) return false;
    void* apps = ClientApps(real);
    typedef int (MCONV *SecFn)(THIS_PARAMS, AppId_t, int, uint8*, int, bool);
    HANDLE heap = GetProcessHeap();
    int cb = 64 * 1024;
    for (int tries = 0; tries < 3; tries++) {
        out.raw = (BYTE*)HeapAlloc(heap, 0, cb);
        if (!out.raw) return false;
        int n = ((SecFn)VFN(apps, ICA_GetAppDataSection))(THIS_ARGS(apps), app, k_EAppInfoSectionDepots, out.raw, cb, false);
        if (n <= 0) { FreeBetas(out); return false; }
        if (n <= cb) { cb = n; break; }
        HeapFree(heap, 0, out.raw); out.raw = nullptr; cb = n;
    }
    if (!out.raw) return false;

    Kv k = { out.raw, out.raw + cb, true };
    if (!KvNeed(k, 1) || *k.p++ != 0) { FreeBetas(out); return false; }
    KvCStr(k);                                           // section root name
    while (k.ok && KvNeed(k, 1)) {
        int t = *k.p++;
        if (t == 8) break;
        const char* key = KvCStr(k);
        if (t == 0 && lstrcmpiA(key, "branches") == 0) {
            while (k.ok && KvNeed(k, 1)) {
                int bt = *k.p++;
                if (bt == 8) break;
                const char* bname = KvCStr(k);
                if (bt != 0) { const char* s; KvValue(k, bt, &s, 2); continue; }
                if (out.n == out.cap) {
                    int nc = out.cap ? out.cap * 2 : 16;
                    void* nb = out.b ? HeapReAlloc(heap, HEAP_ZERO_MEMORY, out.b, nc * sizeof(BetaInfo))
                                     : HeapAlloc(heap, HEAP_ZERO_MEMORY, nc * sizeof(BetaInfo));
                    if (!nb) { k.ok = false; break; }
                    out.b = (BetaInfo*)nb; out.cap = nc;
                }
                BetaInfo& bi = out.b[out.n++];
                StrCopy(bi.name, sizeof(bi.name), bname);
                KvBranch(k, bi);
            }
        } else {
            const char* s;
            int v = KvValue(k, t, &s, 1);
            if (lstrcmpiA(key, "privatebranches") == 0) out.privateBranches = v;
        }
    }
    if (!k.ok) Log("apps: app %u depots section is malformed (%d branches read)", app, out.n);
    return true;
}

static bool ActiveBeta(void* real, AppId_t app, char* buf, int cb) {
    void* am = ClientAppManager(real);
    typedef bool (MCONV *Fn)(THIS_PARAMS, AppId_t, char*, int);
    buf[0] = 0;
    if (!((Fn)VFN(am, ICAM_GetActiveBeta))(THIS_ARGS(am), app, buf, cb) || !buf[0]) StrCopy(buf, cb, "public");
    return true;
}
static bool HasCachedBetaPassword(void* real, AppId_t app, const char* beta) {
    void* am = ClientAppManager(real);
    typedef bool (MCONV *Fn)(THIS_PARAMS, AppId_t, const char*);
    return ((Fn)VFN(am, ICAM_BHasCachedBetaPassword))(THIS_ARGS(am), app, beta);
}
static bool HasLocalContentServer(void* real) {
    void* am = ClientAppManager(real);
    typedef bool (MCONV *Fn)(THIS_PARAMS);
    return ((Fn)VFN(am, ICAM_BHasLocalContentServer))(THIS_ARGS(am));
}

// Installed branch: MountedConfig/BetaKey of the app manifest steamclient keeps
// in the app's library folder ("" when the app has no installed content).
static bool VdfToken(const char*& p, const char* e, char* out, int cb, bool* brace) {
    for (;;) {
        while (p < e && (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')) p++;
        if (p + 1 < e && p[0] == '/' && p[1] == '/') { while (p < e && *p != '\n') p++; continue; }
        break;
    }
    if (p >= e) return false;
    *brace = false;
    if (*p == '{' || *p == '}') { out[0] = *p++; out[1] = 0; *brace = true; return true; }
    int n = 0;
    if (*p == '"') {
        p++;
        while (p < e && *p != '"') { char c = *p++; if (c == '\\' && p < e) c = *p++; if (n < cb - 1) out[n++] = c; }
        if (p < e) p++;
    } else {
        while (p < e && *p != ' ' && *p != '\t' && *p != '\r' && *p != '\n' && *p != '{' && *p != '}') { if (n < cb - 1) out[n++] = *p; p++; }
    }
    out[n] = 0;
    return true;
}
static void InstalledBeta(void* real, AppId_t app, char* out, int cb) {
    out[0] = 0;
    void* am = ClientAppManager(real);
    typedef int (MCONV *FolderFn)(THIS_PARAMS, AppId_t);
    typedef int (MCONV *PathFn)(THIS_PARAMS, int, char*, int);
    int folder = ((FolderFn)VFN(am, ICAM_GetAppLibraryFolder))(THIS_ARGS(am), app);
    if (folder < 0) return;
    char path[MAX_PATH + 64];
    int n = ((PathFn)VFN(am, ICAM_GetLibraryFolderPath))(THIS_ARGS(am), folder, path, MAX_PATH);
    if (n <= 0 || n >= MAX_PATH || !path[0]) return;
    int L = lstrlenA(path);
    if (L && path[L - 1] != '\\' && path[L - 1] != '/') lstrcatA(path, "\\");
    char tail[64]; wsprintfA(tail, "steamapps\\appmanifest_%u.acf", app);
    lstrcatA(path, tail);

    HANDLE f = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return;
    DWORD size = GetFileSize(f, nullptr), got = 0;
    char* buf = (size && size < (8u << 20)) ? (char*)HeapAlloc(GetProcessHeap(), 0, size) : nullptr;
    bool rd = buf && ReadFile(f, buf, size, &got, nullptr);
    CloseHandle(f);
    if (!rd) { if (buf) HeapFree(GetProcessHeap(), 0, buf); return; }

    // AppState { ... MountedConfig { BetaKey "x" } }
    const char* p = buf; const char* e = buf + got;
    char tok[256]; bool br; int depth = 0, mountedDepth = -1; bool haveMounted = false;
    char key[256]; key[0] = 0; bool expectValue = false;
    while (VdfToken(p, e, tok, sizeof(tok), &br)) {
        if (br) {
            if (tok[0] == '{') { if (expectValue && depth == 1 && lstrcmpiA(key, "MountedConfig") == 0) { mountedDepth = depth + 1; haveMounted = true; } depth++; }
            else { if (depth == mountedDepth) mountedDepth = -1; depth--; }
            expectValue = false; continue;
        }
        if (!expectValue) { lstrcpynA(key, tok, sizeof(key)); expectValue = true; continue; }
        if (depth == mountedDepth && lstrcmpiA(key, "BetaKey") == 0) StrCopy(out, cb, tok);
        expectValue = false;
    }
    HeapFree(GetProcessHeap(), 0, buf);
    if (haveMounted && !out[0]) StrCopy(out, cb, "public");
}

static uint32 BetaFlags(void* real, AppId_t app, const BetaInfo& b, const char* active, const char* installed, int lcsKnown, bool lcs) {
    bool available = b.buildid != 0;
    if (b.lcs && !(lcsKnown ? lcs : HasLocalContentServer(real))) available = false;
    if (b.pwd && !HasCachedBetaPassword(real, app, b.name)) available = false;
    uint32 f = 0;
    if (StrEq(b.name, "public"))  f |= k_EBetaBranch_Default;
    if (StrEq(b.name, active))    f |= k_EBetaBranch_Selected;
    if (StrEq(b.name, installed)) f |= k_EBetaBranch_Installed;
    if (b.pwd)                    f |= k_EBetaBranch_Private;
    if (available)                f |= k_EBetaBranch_Available;
    return f;
}

static int MCONV Apps_GetNumBetas(THIS_PARAMS, int* pnAvailable, int* pnPrivate) {
    void* real = W(self_)->real;
    if (pnAvailable) *pnAvailable = 0;
    if (pnPrivate)   *pnPrivate = 0;
    AppId_t app = CurrentAppID(real);
    BetaList l;
    if (!LoadBetas(real, app, l)) return 0;
    int lcsKnown = 0; bool lcs = false;
    for (int i = 0; i < l.n; i++) {
        const BetaInfo& b = l.b[i];
        if (b.pwd && pnPrivate) (*pnPrivate)++;
        if (b.pwd && !HasCachedBetaPassword(real, app, b.name)) continue;
        if (!b.buildid) continue;
        if (b.lcs) { if (!lcsKnown) { lcs = HasLocalContentServer(real); lcsKnown = 1; } if (!lcs) continue; }
        if (pnAvailable) (*pnAvailable)++;
    }
    if (pnPrivate && *pnPrivate == 0) *pnPrivate = l.privateBranches;
    int total = l.n;
    FreeBetas(l);
    return total;
}

static bool GetBetaInfoImpl(void* real, int idx, uint32* flags, uint32* buildid, char* name, int cchName,
                            char* desc, int cchDesc, uint32* lastUpdated) {
    if (flags) *flags = 0;
    if (buildid) *buildid = 0;
    AppId_t app = CurrentAppID(real);
    char active[128], installed[128];
    ActiveBeta(real, app, active, sizeof(active));
    InstalledBeta(real, app, installed, sizeof(installed));
    BetaList l;
    if (!LoadBetas(real, app, l)) return false;
    int at = -1;
    if (idx < 0) { for (int i = 0; i < l.n; i++) if (StrEq(l.b[i].name, active)) { at = i; break; } }
    else if (idx < l.n) at = idx;
    bool ok = at >= 0;
    if (ok) {
        const BetaInfo& b = l.b[at];
        if (flags)       *flags = BetaFlags(real, app, b, active, installed, 0, false);
        if (buildid)     *buildid = b.buildid;
        StrCopy(name, cchName, b.name);
        StrCopy(desc, cchDesc, b.desc);
        if (lastUpdated) *lastUpdated = b.timeupdated;
    }
    FreeBetas(l);
    return ok;
}
static bool MCONV Apps_GetBetaInfo008(THIS_PARAMS, int i, uint32* f, uint32* bid, char* n, int cn, char* d, int cd) {
    return GetBetaInfoImpl(W(self_)->real, i, f, bid, n, cn, d, cd, nullptr);
}
static bool MCONV Apps_GetBetaInfo009(THIS_PARAMS, int i, uint32* f, uint32* bid, char* n, int cn, char* d, int cd, uint32* upd) {
    return GetBetaInfoImpl(W(self_)->real, i, f, bid, n, cn, d, cd, upd);
}

// Same rules as the current client: an empty name means "public"; a password
// branch (or a branch not listed in appinfo) needs its password cached first;
// then the app's BetaKey config value is set - which is exactly what the
// Properties > Betas page does, and Steam schedules the content switch from it.
static bool MCONV Apps_SetActiveBeta(THIS_PARAMS, const char* beta) {
    void* real = W(self_)->real;
    AppId_t app = CurrentAppID(real);
    if (!app) return false;
    const char* name = (beta && *beta) ? beta : "public";
    char cur[128];
    ActiveBeta(real, app, cur, sizeof(cur));
    if (StrEq(cur, name)) return true;
    if (!StrEq(name, "public")) {
        BetaList l;
        if (LoadBetas(real, app, l)) {
            const BetaInfo* b = nullptr;
            for (int i = 0; i < l.n; i++) if (StrEq(l.b[i].name, name)) { b = &l.b[i]; break; }
            bool needPwd = !b || b->pwd;
            FreeBetas(l);
            if (needPwd && !HasCachedBetaPassword(real, app, name)) {
                Log("apps: SetActiveBeta(%s) for app %u refused - branch needs a password that is not cached", name, app);
                return false;
            }
        }
    }
    void* am = ClientAppManager(real);
    typedef bool (MCONV *Fn)(THIS_PARAMS, AppId_t, const char*, const char*);
    if (!((Fn)VFN(am, ICAM_SetAppConfigValue))(THIS_ARGS(am), app, "BetaKey", name)) return false;
    Log("apps: AppID %u beta changed: %s", app, name);
    return true;
}

// Performance setting / render resolution: the current client records these on
// the calling app's running-game state for SteamOS' gamescope; nothing in this
// Windows client consumes them, so they are recorded per process (capability absent).
static struct { bool hasPerf, hasRes; int perf; uint32 w, h; } s_perf;
static void MCONV Apps_SetGamePerformanceSetting(THIS_PARAMS, EGamePerformanceSetting setting) {
    s_perf.hasPerf = true; s_perf.perf = (int)setting;
    Log("apps: app %u game performance setting = %d", CurrentAppID(W(self_)->real), (int)setting);
}
static void MCONV Apps_SetGameRenderResolution(THIS_PARAMS, uint32 w, uint32 h) {
    s_perf.hasRes = true; s_perf.w = w; s_perf.h = h;
    Log("apps: app %u game render resolution = %ux%u", CurrentAppID(W(self_)->real), w, h);
}

// ===========================================================================
// ISteamRemotePlay 003 / 004   (base: the old client's RemotePlay002 adapter)
// ===========================================================================
static uint64 OldSessionSteamID(void* real, RemotePlaySessionID_t sid) {
    typedef void* (MCONV *Fn)(THIS_PARAMS, uint64* ret, RemotePlaySessionID_t);
    uint64 id = 0;
    ((Fn)VFN(real, OLD_RemotePlay002_GetSessionSteamID))(THIS_ARGS(real), &id, sid);
    return id;
}

// In both the old and the current client, GetSessionSteamID only returns a
// Steam ID for Remote Play Together sessions - the same field
// BSessionRemotePlayTogether() reports.
static bool MCONV RP_BSessionRemotePlayTogether(THIS_PARAMS, RemotePlaySessionID_t sid) {
    return OldSessionSteamID(W(self_)->real, sid) != 0;
}

static HANDLE s_rpMap; static const ScRpShared* s_rpView;
static uint32 MCONV RP_GetSessionGuestID(THIS_PARAMS, RemotePlaySessionID_t sid) {
    OldSessionSteamID(W(self_)->real, sid);          // IPC round trip: steam.exe refreshes the snapshot
    if (!s_rpView) {
        EnterCriticalSection(&s_lock);
        if (!s_rpView) {
            s_rpMap = OpenFileMappingW(FILE_MAP_READ, FALSE, SC_RP_SHARED_NAME);
            if (s_rpMap) s_rpView = (const ScRpShared*)MapViewOfFile(s_rpMap, FILE_MAP_READ, 0, 0, sizeof(ScRpShared));
        }
        LeaveCriticalSection(&s_lock);
        if (!s_rpView) { Log("remoteplay: session snapshot not available (sc_ext adapters off in steam.exe?)"); return 0; }
    }
    for (int tries = 0; tries < 1000; tries++) {
        long s1 = s_rpView->seq;
        if (s1 & 1) { YieldProcessor(); continue; }
        MemoryBarrier();
        uint32 guest = 0; bool found = false;
        uint32 n = s_rpView->count; if (n > 32) n = 32;
        for (uint32 i = 0; i < n; i++) if (s_rpView->s[i].sessionID == sid) { guest = s_rpView->s[i].guestID; found = true; break; }
        MemoryBarrier();
        if (s_rpView->seq == s1) return found ? guest : 0;
    }
    return 0;
}

static int SessionAvatar(Wrap* w, RemotePlaySessionID_t sid, int slot) {
    uint64 id = OldSessionSteamID(w->real, sid);
    if (!id) return 0;
    void* fr = s_resolveOrig(w->hUser, w->hPipe, "SteamFriends017", "Friends");
    if (!fr) return 0;
    typedef int (MCONV *Fn)(THIS_PARAMS, uint64);
    return ((Fn)VFN(fr, slot))(THIS_ARGS(fr), id);
}
static int MCONV RP_GetSmallSessionAvatar(THIS_PARAMS, RemotePlaySessionID_t sid)  { return SessionAvatar(W(self_), sid, OLD_Friends017_GetSmallFriendAvatar); }
static int MCONV RP_GetMediumSessionAvatar(THIS_PARAMS, RemotePlaySessionID_t sid) { return SessionAvatar(W(self_), sid, OLD_Friends017_GetMediumFriendAvatar); }
static int MCONV RP_GetLargeSessionAvatar(THIS_PARAMS, RemotePlaySessionID_t sid)  { return SessionAvatar(W(self_), sid, OLD_Friends017_GetLargeFriendAvatar); }

// Valve's own RemotePlay002 adapter maps BStartRemotePlayTogether(true) onto
// ShowRemotePlayTogetherUI(); this is the reverse of that.
static bool MCONV RP_ShowRemotePlayTogetherUI(THIS_PARAMS) {
    void* real = W(self_)->real;
    typedef bool (MCONV *Fn)(THIS_PARAMS, bool);
    return ((Fn)VFN(real, OLD_RemotePlay002_BStartRemotePlayTogether))(THIS_ARGS(real), true);
}

// Direct input: the July 2023 streaming host cannot deliver raw guest input to a
// game, so enabling it fails (the documented "not supported" result) and the
// input queue stays empty.  Cursor calls only apply while direct input is on.
static bool MCONV RP_BEnableDirectInput(THIS_PARAMS) {
    static volatile LONG once;
    if (!InterlockedExchange(&once, 1)) Log("remoteplay: direct input requested - not supported by this client");
    return false;
}
static void   MCONV RP_DisableDirectInput(THIS_PARAMS) {}
static uint32 MCONV RP_GetInput(THIS_PARAMS, RemotePlayInput_t* p, uint32 max) { return 0; }
static void   MCONV RP_SetMouseVisibility(THIS_PARAMS, RemotePlaySessionID_t, bool) {}
static void   MCONV RP_SetMousePosition(THIS_PARAMS, RemotePlaySessionID_t, float, float) {}
static RemotePlayCursorID_t MCONV RP_CreateMouseCursor(THIS_PARAMS, int, int, int, int, const void*, int) { return 0; }
static void   MCONV RP_SetMouseCursor(THIS_PARAMS, RemotePlaySessionID_t, RemotePlayCursorID_t) {}

// ===========================================================================
// ISteamUGC 018 / 019 / 020 / 021   (base: the old client's UGC017 adapter)
// ===========================================================================
#if SC_X64
static const int kUgcClientOff = 0x80;        // CAdapterSteamUGC017 -> IClientUGC*
#else
static const int kUgcClientOff = 0x58;
#endif
#define ICUGC_GetItemState           74   // uint32 (AppId_t, PublishedFileId_t)
#define ICUGC_GetNumDownloadedItems  94   // uint32 (AppId_t)
#define ICUGC_GetDownloadedItems     95   // uint32 (AppId_t, PublishedFileId_t*, uint32)
#define OLD_UGC017_GetItemState      72   // reads the game ID (used to find it)

static void* ClientUGC(void* real) { return *(void**)((BYTE*)real + kUgcClientOff); }
static AppId_t UgcAppID(void* real) { return CurrentAppIDFrom(VFN(real, OLD_UGC017_GetItemState)); }

static const size_t kUgcDetailsOld = offsetof(SteamUGCDetails_t, m_ulTotalFilesSize);   // 1.57 struct size
static_assert(offsetof(SteamUGCDetails_t, m_ulTotalFilesSize) == 9776, "SteamUGCDetails_t (1.57 part)");
static_assert(sizeof(SteamUGCRequestUGCDetailsResult_t) == 9792 &&
              offsetof(SteamUGCRequestUGCDetailsResult_t, m_bCachedData) == 9784, "SteamUGCRequestUGCDetailsResult_t");

// update handle -> item (to key the extra item-update fields steam.exe adds)
struct UpdH { UGCUpdateHandle_t h; AppId_t app; PublishedFileId_t file; };
static UpdH s_upd[64]; static int s_updNext;
static bool UpdLookup(UGCUpdateHandle_t h, PublishedFileId_t* file) {
    for (const UpdH& u : s_upd) if (u.h == h && h != k_UGCUpdateHandleInvalid) { *file = u.file; return true; }
    return false;
}

static UGCUpdateHandle_t MCONV UGC_StartItemUpdate(THIS_PARAMS, AppId_t app, PublishedFileId_t file) {
    void* real = W(self_)->real;
    typedef UGCUpdateHandle_t (MCONV *Fn)(THIS_PARAMS, AppId_t, PublishedFileId_t);
    UGCUpdateHandle_t h = ((Fn)VFN(real, OLD_UGC017_StartItemUpdate))(THIS_ARGS(real), app, file);
    if (h != k_UGCUpdateHandleInvalid) {
        EnterCriticalSection(&s_lock);
        s_upd[s_updNext++ & 63] = { h, app, file };
        LeaveCriticalSection(&s_lock);
    }
    return h;
}

static bool QueueItemExtra(UGCUpdateHandle_t h, uint32 flag, bool adminTags, const char* mn, const char* mx) {
    PublishedFileId_t file;
    EnterCriticalSection(&s_lock);
    bool known = UpdLookup(h, &file);
    LeaveCriticalSection(&s_lock);
    if (!known) return false;
    if (!ScShared_Lock()) return false;
    ScShared* sh = ScShared_Get();
    ScUgcExtra* x = ScUgcExtra_Slot(sh, file);
    x->flags |= flag;
    if (flag == SC_EXTRA_ADMINTAGS) x->adminTags = adminTags;
    if (flag == SC_EXTRA_BRANCHES) { lstrcpynA(x->min, mn ? mn : "", SC_BRANCH_MAX); lstrcpynA(x->max, mx ? mx : "", SC_BRANCH_MAX); }
    ScShared_Unlock();
    return true;
}

// bAllowAdminTags travels as CMsgClientUCMUpdatePublishedFile.allow_admin_tags (31)
static bool MCONV UGC_SetItemTags(THIS_PARAMS, UGCUpdateHandle_t h, const SteamParamStringArray_t* tags, bool allowAdmin) {
    void* real = W(self_)->real;
    typedef bool (MCONV *Fn)(THIS_PARAMS, UGCUpdateHandle_t, const SteamParamStringArray_t*);
    bool ok = ((Fn)VFN(real, OLD_UGC017_SetItemTags))(THIS_ARGS(real), h, tags);
    if (ok && allowAdmin && !QueueItemExtra(h, SC_EXTRA_ADMINTAGS, true, nullptr, nullptr))
        Log("ugc: SetItemTags(bAllowAdminTags) - update handle not started through this interface");
    return ok;
}

// game_branch_min/max (33/34); an empty string means "any" on that end
static bool MCONV UGC_SetRequiredGameVersions(THIS_PARAMS, UGCUpdateHandle_t h, const char* mn, const char* mx) {
    if (PbStrLen(mn) >= SC_BRANCH_MAX || PbStrLen(mx) >= SC_BRANCH_MAX) return false;
    return QueueItemExtra(h, SC_EXTRA_BRANCHES, false, mn, mx);
}

// admin_query (QueryFiles 47 / GetUserFiles 38 / GetDetails 18), added by steam.exe
static bool MCONV UGC_SetAdminQuery(THIS_PARAMS, UGCUpdateHandle_t h, bool admin) {
    if (h == k_UGCQueryHandleInvalid || !ScShared_Lock()) return false;
    ScShared* sh = ScShared_Get();
    ScAdminQ* slot = nullptr;
    for (ScAdminQ& a : sh->adminQ) if (a.handle == h) { slot = &a; break; }
    if (!slot) { slot = &sh->adminQ[0]; for (ScAdminQ& a : sh->adminQ) if (!a.handle || a.seq < slot->seq) slot = &a; }
    slot->handle = h; slot->admin = admin; slot->seq = ++sh->seq;
    ScShared_Unlock();
    return true;
}

static bool OldQueryResult(void* real, UGCQueryHandle_t h, uint32 i, SteamUGCDetails_t* out) {
    typedef bool (MCONV *Fn)(THIS_PARAMS, UGCQueryHandle_t, uint32, SteamUGCDetails_t*);
    return ((Fn)VFN(real, OLD_UGC017_GetQueryUGCResult))(THIS_ARGS(real), h, i, out);
}
// m_ulTotalFilesSize = PublishedFileDetails.file_size (64-bit); the old client keeps
// only its low 32 bits (m_nFileSize), steam.exe captures the full value.
static uint64 TotalFilesSize(const SteamUGCDetails_t* d) {
    uint64 total = (uint32)d->m_nFileSize;
    if (ScShared_Lock()) {
        if (ScUgcFile* f = ScUgcFile_Find(ScShared_Get(), d->m_nPublishedFileId))
            if ((uint32)f->fileSize == (uint32)d->m_nFileSize) total = f->fileSize;
        ScShared_Unlock();
    }
    return total;
}
static bool MCONV UGC_GetQueryUGCResult(THIS_PARAMS, UGCQueryHandle_t h, uint32 i, SteamUGCDetails_t* out) {
    if (!out) return false;
    SteamUGCDetails_t* tmp = (SteamUGCDetails_t*)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(SteamUGCDetails_t));
    if (!tmp) return false;
    bool ok = OldQueryResult(W(self_)->real, h, i, tmp);
    if (ok) {
        CopyMemory(out, tmp, kUgcDetailsOld);
        out->m_ulTotalFilesSize = TotalFilesSize(out);
    }
    HeapFree(GetProcessHeap(), 0, tmp);
    return ok;
}

// supported game versions = the item's author snapshots (branch min/max)
static bool ItemSnapshots(void* real, UGCQueryHandle_t h, uint32 i, ScUgcFile* out) {
    SteamUGCDetails_t* tmp = (SteamUGCDetails_t*)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(SteamUGCDetails_t));
    if (!tmp) return false;
    bool ok = OldQueryResult(real, h, i, tmp);
    PublishedFileId_t id = tmp->m_nPublishedFileId;
    HeapFree(GetProcessHeap(), 0, tmp);
    ZeroMemory(out, sizeof(*out));
    if (!ok) return false;
    if (ScShared_Lock()) {
        if (ScUgcFile* f = ScUgcFile_Find(ScShared_Get(), id)) *out = *f;
        ScShared_Unlock();
    }
    return true;
}
static uint32 MCONV UGC_GetNumSupportedGameVersions(THIS_PARAMS, UGCQueryHandle_t h, uint32 i) {
    ScUgcFile f;
    return ItemSnapshots(W(self_)->real, h, i, &f) ? f.nSnap : 0;
}
static bool MCONV UGC_GetSupportedGameVersionData(THIS_PARAMS, UGCQueryHandle_t h, uint32 i, uint32 v,
                                                  char* mn, char* mx, uint32 cch) {
    ScUgcFile f;
    if (!ItemSnapshots(W(self_)->real, h, i, &f) || v >= f.nSnap) return false;
    const ScUgcSnap& s = f.snap[v];
    if (PbStrLen(s.min) >= cch || PbStrLen(s.max) >= cch) return false;
    if (mn) lstrcpynA(mn, s.min, cch);
    if (mx) lstrcpynA(mx, s.max, cch);
    return true;
}

// ---- locally disabled items / load order (SDK 1.62) --------------------------
// Kept per account and app in userdata\<account>\<appid>\ugc\sc_ext_workshop.txt
// ("disabled <id>" / "order <id>" lines): the subscription cache file the current
// client stores them in is rewritten by the old client, which would drop them.
struct LocalUgc { PublishedFileId_t* dis; int nDis; PublishedFileId_t* ord; int nOrd; };
static uint32 AccountID(int hUser, int hPipe) {
    void* u = s_resolveOrig(hUser, hPipe, "SteamUser023", "User");
    if (!u) return 0;
    typedef void* (MCONV *Fn)(THIS_PARAMS, uint64* ret);
    uint64 id = 0;
    ((Fn)VFN(u, OLD_User_GetSteamID))(THIS_ARGS(u), &id);
    return (uint32)id;
}
unsigned int AdapterAccountID(int hUser, int hPipe) { return AccountID(hUser, hPipe); }
unsigned int AdapterAppID(int hUser, int hPipe) {
    void* ut = s_resolveOrig(hUser, hPipe, "SteamUtils010", "Utils");
    typedef uint32 (MCONV *AppFn)(THIS_PARAMS);
    return ut ? ((AppFn)VFN(ut, OLD_Utils010_GetAppID))(THIS_ARGS(ut)) : 0;
}
static bool LocalUgcPath(Wrap* w, AppId_t app, WCHAR* path, bool mkdirs) {
    uint32 acct = AccountID(w->hUser, w->hPipe);
    if (!acct || !app) return false;
    wsprintfW(path, L"%suserdata\\%u", ScSteamRoot(), acct);
    if (mkdirs) CreateDirectoryW(path, nullptr);
    WCHAR t[64]; wsprintfW(t, L"\\%u", app); lstrcatW(path, t);
    if (mkdirs) CreateDirectoryW(path, nullptr);
    lstrcatW(path, L"\\ugc");
    if (mkdirs) CreateDirectoryW(path, nullptr);
    lstrcatW(path, L"\\sc_ext_workshop.txt");
    return true;
}
static void LocalUgcFree(LocalUgc& l) {
    if (l.dis) HeapFree(GetProcessHeap(), 0, l.dis);
    if (l.ord) HeapFree(GetProcessHeap(), 0, l.ord);
    ZeroMemory(&l, sizeof(l));
}
static void LocalUgcAdd(PublishedFileId_t*& v, int& n, PublishedFileId_t id) {
    for (int i = 0; i < n; i++) if (v[i] == id) return;
    if ((n & 63) == 0) {
        void* nv = v ? HeapReAlloc(GetProcessHeap(), 0, v, (n + 64) * sizeof(*v)) : HeapAlloc(GetProcessHeap(), 0, 64 * sizeof(*v));
        if (!nv) return;
        v = (PublishedFileId_t*)nv;
    }
    v[n++] = id;
}
static void U64ToStr(uint64 v, char* out) {           // no 64-bit division (no CRT helpers on x86)
    static const uint64 p10[20] = { 10000000000000000000ull, 1000000000000000000ull, 100000000000000000ull,
        10000000000000000ull, 1000000000000000ull, 100000000000000ull, 10000000000000ull, 1000000000000ull,
        100000000000ull, 10000000000ull, 1000000000ull, 100000000ull, 10000000ull, 1000000ull, 100000ull,
        10000ull, 1000ull, 100ull, 10ull, 1ull };
    int n = 0;
    for (int i = 0; i < 20; i++) {
        char d = '0';
        while (v >= p10[i]) { v -= p10[i]; d++; }
        if (d != '0' || n || i == 19) out[n++] = d;
    }
    out[n] = 0;
}
static bool StartsWith(const char* s, const char* pre, const char** rest) {
    while (*pre) { if (*s != *pre) return false; s++; pre++; }
    *rest = s; return true;
}
static uint64 ParseU64(const char*& p) { uint64 v = 0; while (*p >= '0' && *p <= '9') v = v * 10 + (uint64)(*p++ - '0'); return v; }
static void LocalUgcLoad(Wrap* w, AppId_t app, LocalUgc& l) {
    ZeroMemory(&l, sizeof(l));
    WCHAR path[MAX_PATH + 64];
    if (!LocalUgcPath(w, app, path, false)) return;
    HANDLE f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return;
    DWORD size = GetFileSize(f, nullptr), got = 0;
    char* buf = (size && size < (4u << 20)) ? (char*)HeapAlloc(GetProcessHeap(), 0, size + 1) : nullptr;
    bool ok = buf && ReadFile(f, buf, size, &got, nullptr);
    CloseHandle(f);
    if (!ok) { if (buf) HeapFree(GetProcessHeap(), 0, buf); return; }
    buf[got] = 0;
    for (const char* p = buf; *p; ) {
        const char* line = p;
        while (*p && *p != '\n') p++;
        if (*p) p++;
        const char* q;
        if (StartsWith(line, "disabled ", &q))   LocalUgcAdd(l.dis, l.nDis, ParseU64(q));
        else if (StartsWith(line, "order ", &q)) LocalUgcAdd(l.ord, l.nOrd, ParseU64(q));
    }
    HeapFree(GetProcessHeap(), 0, buf);
}
static bool LocalUgcSave(Wrap* w, AppId_t app, const LocalUgc& l) {
    WCHAR path[MAX_PATH + 64];
    if (!LocalUgcPath(w, app, path, true)) return false;
    int cap = 128 + (l.nDis + l.nOrd) * 32;
    char* buf = (char*)HeapAlloc(GetProcessHeap(), 0, cap);
    if (!buf) return false;
    int n = wsprintfA(buf, "// sc_ext: workshop items disabled locally and local load order (ISteamUGC 021)\r\n");
    char num[32];
    for (int i = 0; i < l.nDis; i++) { U64ToStr(l.dis[i], num); n += wsprintfA(buf + n, "disabled %s\r\n", num); }
    for (int i = 0; i < l.nOrd; i++) { U64ToStr(l.ord[i], num); n += wsprintfA(buf + n, "order %s\r\n", num); }
    HANDLE f = CreateFileW(path, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    DWORD wr = 0;
    bool ok = f != INVALID_HANDLE_VALUE && WriteFile(f, buf, n, &wr, nullptr) && wr == (DWORD)n;
    if (f != INVALID_HANDLE_VALUE) CloseHandle(f);
    HeapFree(GetProcessHeap(), 0, buf);
    return ok;
}
// subscribed items in load order, optionally without locally disabled ones
static uint32 SubscribedList(Wrap* w, PublishedFileId_t* out, uint32 cMax, bool includeDisabled, uint32* total) {
    void* real = w->real;
    typedef uint32 (MCONV *NumFn)(THIS_PARAMS);
    typedef uint32 (MCONV *GetFn)(THIS_PARAMS, PublishedFileId_t*, uint32);
    uint32 n = ((NumFn)VFN(real, OLD_UGC017_GetNumSubscribedItems))(THIS_ARGS(real));
    PublishedFileId_t* all = n ? (PublishedFileId_t*)HeapAlloc(GetProcessHeap(), 0, n * sizeof(PublishedFileId_t)) : nullptr;
    if (n && !all) { if (total) *total = 0; return 0; }
    if (n) n = ((GetFn)VFN(real, OLD_UGC017_GetSubscribedItems))(THIS_ARGS(real), all, n);
    LocalUgc l; LocalUgcLoad(w, UgcAppID(real), l);
    PublishedFileId_t* res = n ? (PublishedFileId_t*)HeapAlloc(GetProcessHeap(), 0, n * sizeof(PublishedFileId_t)) : nullptr;
    uint32 m = 0;
    auto disabled = [&](PublishedFileId_t id) { for (int k = 0; k < l.nDis; k++) if (l.dis[k] == id) return true; return false; };
    auto taken = [&](PublishedFileId_t id) { for (uint32 k = 0; k < m; k++) if (res[k] == id) return true; return false; };
    if (res) {
        for (int k = 0; k < l.nOrd; k++)                         // stored load order first ...
            for (uint32 j = 0; j < n; j++) if (all[j] == l.ord[k] && !taken(all[j])) { res[m++] = all[j]; break; }
        for (uint32 j = 0; j < n; j++) if (!taken(all[j])) res[m++] = all[j];   // ... then the rest as subscribed
    }
    uint32 count = 0, copied = 0;
    for (uint32 j = 0; j < m; j++) {
        if (!includeDisabled && disabled(res[j])) continue;
        if (out && copied < cMax) out[copied++] = res[j];
        count++;
    }
    LocalUgcFree(l);
    if (all) HeapFree(GetProcessHeap(), 0, all);
    if (res) HeapFree(GetProcessHeap(), 0, res);
    if (total) *total = count;
    return copied;
}
static uint32 MCONV UGC_GetNumSubscribedItems(THIS_PARAMS, bool includeDisabled) {
    uint32 total = 0; SubscribedList(W(self_), nullptr, 0, includeDisabled, &total); return total;
}
static uint32 MCONV UGC_GetSubscribedItems(THIS_PARAMS, PublishedFileId_t* v, uint32 cMax, bool includeDisabled) {
    return v ? SubscribedList(W(self_), v, cMax, includeDisabled, nullptr) : 0;
}
static bool MCONV UGC_SetItemsDisabledLocally(THIS_PARAMS, PublishedFileId_t* v, uint32 n, bool disabled) {
    Wrap* w = W(self_); AppId_t app = UgcAppID(w->real);
    if (!v || !n || !app) return false;
    LocalUgc l; LocalUgcLoad(w, app, l);
    for (uint32 i = 0; i < n; i++) {
        if (disabled) LocalUgcAdd(l.dis, l.nDis, v[i]);
        else for (int k = 0; k < l.nDis; k++) if (l.dis[k] == v[i]) { l.dis[k] = l.dis[--l.nDis]; break; }
    }
    bool ok = LocalUgcSave(w, app, l);
    LocalUgcFree(l);
    Log("ugc: [AppID %u] Set %u item(s) to %s locally", app, n, disabled ? "disabled" : "enabled");
    return ok;
}
static bool MCONV UGC_SetSubscriptionsLoadOrder(THIS_PARAMS, PublishedFileId_t* v, uint32 n) {
    Wrap* w = W(self_); AppId_t app = UgcAppID(w->real);
    if (!app || (n && !v)) return false;
    LocalUgc l; LocalUgcLoad(w, app, l);
    l.nOrd = 0;
    for (uint32 i = 0; i < n; i++) LocalUgcAdd(l.ord, l.nOrd, v[i]);
    bool ok = LocalUgcSave(w, app, l);
    LocalUgcFree(l);
    Log("ugc: [AppID %u] Setting local load order for %u workshop item(s)", app, n);
    return ok;
}

// ---- downloaded (unsubscribed) items, SDK 1.64 -----------------------------
static uint32 MCONV UGC_GetNumDownloadedItems(THIS_PARAMS) {
    void* real = W(self_)->real; void* cu = ClientUGC(real);
    typedef uint32 (MCONV *Fn)(THIS_PARAMS, AppId_t);
    return ((Fn)VFN(cu, ICUGC_GetNumDownloadedItems))(THIS_ARGS(cu), UgcAppID(real));
}
static uint32 MCONV UGC_GetDownloadedItems(THIS_PARAMS, PublishedFileId_t* v, uint32 cMax) {
    void* real = W(self_)->real; void* cu = ClientUGC(real);
    typedef uint32 (MCONV *Fn)(THIS_PARAMS, AppId_t, PublishedFileId_t*, uint32);
    return ((Fn)VFN(cu, ICUGC_GetDownloadedItems))(THIS_ARGS(cu), UgcAppID(real), v, cMax);
}
// The old client has the downloaded-item bookkeeping but no IPC method to drop an
// item; the request is posted to steam.exe, which performs the current client's
// MarkItemAsUnused while handling an IClientUGC::GetItemState call for the item.
static bool MCONV UGC_MarkDownloadedItemAsUnused(THIS_PARAMS, PublishedFileId_t file) {
    void* real = W(self_)->real; void* cu = ClientUGC(real);
    AppId_t app = UgcAppID(real);
    if (!app || !file || !ScShared_Lock()) return false;
    ScShared* sh = ScShared_Get();
    ScMarkUnused* slot = nullptr;
    for (ScMarkUnused& m : sh->markUnused) if (m.state == 0) { slot = &m; break; }
    if (slot) { slot->state = 1; slot->appid = app; slot->fileid = file; slot->result = 0; slot->pid = GetCurrentProcessId(); }
    ScShared_Unlock();
    if (!slot) return false;
    typedef uint32 (MCONV *Fn)(THIS_PARAMS, AppId_t, PublishedFileId_t);
    ((Fn)VFN(cu, ICUGC_GetItemState))(THIS_ARGS(cu), app, file);       // handled inside steam.exe
    bool done = false, result = false;
    if (ScShared_Lock()) {
        done = slot->state == 2; result = done && slot->result;
        slot->state = 0;
        ScShared_Unlock();
    }
    if (!done) Log("ugc: MarkDownloadedItemAsUnused - steam.exe did not handle the request (adapters_in_steam off?)");
    return result;
}

// ---- call results whose struct changed after SDK 1.57 ----------------------
// SteamUGCRequestUGCDetailsResult_t: SteamUGCDetails_t gained m_ulTotalFilesSize
// (1.60), which moves m_bCachedData; the old client stores the 1.57 layout.
int AdapterGetAPICallResult(int iCallback, void* buf, int cub, bool* failed, OldCallResultFn old, void* ctx) {
    if (iCallback == SteamUGCRequestUGCDetailsResult_t::k_iCallback && cub == (int)sizeof(SteamUGCRequestUGCDetailsResult_t) && buf) {
        const int oldSize = (int)kUgcDetailsOld + 8;
        uint8* tmp = (uint8*)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, oldSize);
        if (!tmp) return 0;
        bool ok = old(ctx, tmp, oldSize, failed);
        if (ok) {
            SteamUGCRequestUGCDetailsResult_t* r = (SteamUGCRequestUGCDetailsResult_t*)buf;
            ZeroMemory(r, sizeof(*r));
            CopyMemory(&r->m_details, tmp, kUgcDetailsOld);
            r->m_details.m_ulTotalFilesSize = TotalFilesSize(&r->m_details);
            r->m_bCachedData = tmp[kUgcDetailsOld] != 0;
        }
        HeapFree(GetProcessHeap(), 0, tmp);
        return ok ? 1 : 0;
    }
    return -1;
}
struct UtilsCR { void* real; SteamAPICall_t h; int iCallback; };
static bool UtilsOldCallResult(void* ctx, void* buf, int cub, bool* failed) {
    UtilsCR* c = (UtilsCR*)ctx;
    typedef bool (MCONV *Fn)(THIS_PARAMS, SteamAPICall_t, void*, int, int, bool*);
    return ((Fn)VFN(c->real, OLD_Utils010_GetAPICallResult))(THIS_ARGS(c->real), c->h, buf, cub, c->iCallback, failed);
}
static bool MCONV Utils_GetAPICallResult(THIS_PARAMS, SteamAPICall_t h, void* buf, int cub, int iCallback, bool* failed) {
    int l = LcrGetResult(h, buf, cub, iCallback, failed);       // call results produced in this process
    if (l >= 0) return l != 0;
    UtilsCR c = { W(self_)->real, h, iCallback };
    int r = AdapterGetAPICallResult(iCallback, buf, cub, failed, UtilsOldCallResult, &c);
    if (r >= 0) return r != 0;
    return UtilsOldCallResult(&c, buf, cub, failed);
}

static bool MCONV Utils_IsAPICallCompleted(THIS_PARAMS, SteamAPICall_t h, bool* failed) {
    int l = LcrIsCompleted(h, failed);
    if (l >= 0) return l != 0;
    void* real = W(self_)->real;
    typedef bool (MCONV *Fn)(THIS_PARAMS, SteamAPICall_t, bool*);
    return ((Fn)VFN(real, OLD_Utils010_IsAPICallCompleted))(THIS_ARGS(real), h, failed);
}
static ESteamAPICallFailure MCONV Utils_GetAPICallFailureReason(THIS_PARAMS, SteamAPICall_t h) {
    int l = LcrFailureReason(h);
    if (l != -2) return (ESteamAPICallFailure)l;
    void* real = W(self_)->real;
    typedef ESteamAPICallFailure (MCONV *Fn)(THIS_PARAMS, SteamAPICall_t);
    return ((Fn)VFN(real, OLD_Utils010_GetAPICallFailureReason))(THIS_ARGS(real), h);
}

// ---------------------------------------------------------------------------
struct CustomDef { const char* name; void* fn; };
static const CustomDef k_Customs[] = {
    { "DismissGamepadTextInput",           (void*)Utils_DismissGamepadTextInput },
    { "IsRunningOnSteamHardware",          (void*)Utils_IsRunningOnSteamHardware },
    { "GetSteamHardwareDefaultConfig",     (void*)Utils_GetSteamHardwareDefaultConfig },
    { "IsRunningUnderProton",              (void*)Utils_IsRunningUnderProton },
    { "Legacy_TriggerHapticPulse",         (void*)Input_Legacy_TriggerHapticPulse },
    { "Legacy_TriggerRepeatedHapticPulse", (void*)Input_Legacy_TriggerRepeatedHapticPulse },
    { "SendMessages",                      (void*)NS_SendMessages },
    { "ServerFriends",                     (void*)MMS_ServerFriends },
    { "CancelServerQuery",                 (void*)MMS_CancelServerQuery },
    { "GetNumBetas",                       (void*)Apps_GetNumBetas },
    { "GetBetaInfo008",                    (void*)Apps_GetBetaInfo008 },
    { "GetBetaInfo009",                    (void*)Apps_GetBetaInfo009 },
    { "SetActiveBeta",                     (void*)Apps_SetActiveBeta },
    { "SetGamePerformanceSetting",         (void*)Apps_SetGamePerformanceSetting },
    { "SetGameRenderResolution",           (void*)Apps_SetGameRenderResolution },
    { "BSessionRemotePlayTogether",        (void*)RP_BSessionRemotePlayTogether },
    { "GetSessionGuestID",                 (void*)RP_GetSessionGuestID },
    { "GetSmallSessionAvatar",             (void*)RP_GetSmallSessionAvatar },
    { "GetMediumSessionAvatar",            (void*)RP_GetMediumSessionAvatar },
    { "GetLargeSessionAvatar",             (void*)RP_GetLargeSessionAvatar },
    { "ShowRemotePlayTogetherUI",          (void*)RP_ShowRemotePlayTogetherUI },
    { "BEnableRemotePlayTogetherDirectInput", (void*)RP_BEnableDirectInput },
    { "DisableRemotePlayTogetherDirectInput", (void*)RP_DisableDirectInput },
    { "GetInput",                          (void*)RP_GetInput },
    { "SetMouseVisibility",                (void*)RP_SetMouseVisibility },
    { "SetMousePosition",                  (void*)RP_SetMousePosition },
    { "CreateMouseCursor",                 (void*)RP_CreateMouseCursor },
    { "SetMouseCursor",                    (void*)RP_SetMouseCursor },
    { "GetServerDetails",                  (void*)MMS_GetServerDetails },
    { "PingServer",                        (void*)MMS_PingServer },
    { "ReleaseRequest",                    (void*)MMS_ReleaseRequest },
    { "GetAPICallResult",                  (void*)Utils_GetAPICallResult },
    { "IsAPICallCompleted",                (void*)Utils_IsAPICallCompleted },
    { "GetAPICallFailureReason",           (void*)Utils_GetAPICallFailureReason },
    { "StartItemUpdate",                   (void*)UGC_StartItemUpdate },
    { "SetItemTags",                       (void*)UGC_SetItemTags },
    { "SetAdminQuery",                     (void*)UGC_SetAdminQuery },
    { "GetQueryUGCResult",                 (void*)UGC_GetQueryUGCResult },
    { "GetNumSupportedGameVersions",       (void*)UGC_GetNumSupportedGameVersions },
    { "GetSupportedGameVersionData",       (void*)UGC_GetSupportedGameVersionData },
    { "SetRequiredGameVersions",           (void*)UGC_SetRequiredGameVersions },
    { "GetNumSubscribedItems",             (void*)UGC_GetNumSubscribedItems },
    { "GetSubscribedItems",                (void*)UGC_GetSubscribedItems },
    { "SetItemsDisabledLocally",           (void*)UGC_SetItemsDisabledLocally },
    { "SetSubscriptionsLoadOrder",         (void*)UGC_SetSubscriptionsLoadOrder },
    { "MarkDownloadedItemAsUnused",        (void*)UGC_MarkDownloadedItemAsUnused },
    { "GetNumDownloadedItems",             (void*)UGC_GetNumDownloadedItems },
    { "GetDownloadedItems",                (void*)UGC_GetDownloadedItems },
};

// ===========================================================================
// adapter construction / lookup
// ===========================================================================
static const int kNumAdapters = sizeof(k_Adapters) / sizeof(k_Adapters[0]);
static void** s_vtables[kNumAdapters];
static bool   s_bad[kNumAdapters];

static void** VtableFor(int idx) {
    if (s_vtables[idx] || s_bad[idx]) return s_vtables[idx];
    const AdapterDef& d = k_Adapters[idx];
    void** vt = (void**)HeapAlloc(GetProcessHeap(), 0, d.count * sizeof(void*));
    for (int i = 0; i < d.count; i++) {
        const SlotDef& s = d.slots[i];
        if (s.oldSlot >= 0 && s.oldSlot < kMaxSlot) { vt[i] = s_thunks[s.oldSlot]; continue; }
        void* fn = nullptr;
        for (const CustomDef& c : k_Customs) if (lstrcmpA(c.name, s.custom) == 0) { fn = c.fn; break; }
        if (!fn) { Log("adapter %s: no implementation for slot %d (%s) - adapter disabled", d.version, i, s.custom);
                   s_bad[idx] = true; HeapFree(GetProcessHeap(), 0, vt); return nullptr; }
        vt[i] = fn;
    }
    s_vtables[idx] = vt;
    return vt;
}

static int FindAdapter(const char* ver) {
    if (!ver) return -1;
    for (int i = 0; i < kNumAdapters; i++) if (lstrcmpA(k_Adapters[i].version, ver) == 0) return i;
    return -1;
}

static const int kMaxWraps = 512;
static Wrap* s_wraps[kMaxWraps]; static int s_wrapCount;

static void* GetWrapper(int idx, void* real, int hUser, int hPipe) {
    EnterCriticalSection(&s_lock);
    for (int i = 0; i < s_wrapCount; i++)
        if (s_wraps[i]->real == real && s_wraps[i]->def == &k_Adapters[idx]) { Wrap* w = s_wraps[i]; LeaveCriticalSection(&s_lock); return w; }
    void** vt = VtableFor(idx);
    Wrap* w = nullptr;
    if (vt && s_wrapCount < kMaxWraps) {
        w = (Wrap*)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(Wrap));
        w->vtbl = vt; w->real = real; w->def = &k_Adapters[idx]; w->hUser = hUser; w->hPipe = hPipe;
        s_wraps[s_wrapCount++] = w;
    }
    LeaveCriticalSection(&s_lock);
    if (!w) return nullptr;
    Log("adapter %s -> %s created (user %d, pipe %d)", k_Adapters[idx].version, k_Adapters[idx].base, hUser, hPipe);

    // ISteamUserStats 013 dropped RequestCurrentStats(): the client now loads the
    // current user's stats itself, so do that when the interface is first handed out.
    if (lstrcmpA(k_Adapters[idx].version, "STEAMUSERSTATS_INTERFACE_VERSION013") == 0) {
        typedef bool (MCONV *Fn)(THIS_PARAMS);
        bool ok = ((Fn)VFN(real, OLD_UserStats012_RequestCurrentStats))(THIS_ARGS(real));
        Log("userstats013: requested current stats (%d)", ok);
    }
    return w;
}

// returns true if handled (result in *out)
bool AdapterResolve(int hUser, int hPipe, const char* ver, const char* prefix, void** out) {
    if (TimelineResolve(hUser, hPipe, ver, out)) return true;   // no old-client base: implemented in-process
    int idx = FindAdapter(ver);
    if (idx < 0) return false;
    void* base = s_resolveOrig(hUser, hPipe, k_Adapters[idx].base, prefix);
    *out = base ? GetWrapper(idx, base, hUser, hPipe) : nullptr;
    if (!base) Log("adapter %s: base %s unavailable", ver, k_Adapters[idx].base);
    return true;
}

static bool IsClientAdapter(int idx) { return lstrcmpA(k_Adapters[idx].base, "SteamClient020") == 0; }

static void* CreateClientAdapter(int idx) {
    void* base = s_createOrig(k_Adapters[idx].base, nullptr);
    return base ? GetWrapper(idx, base, 0, 0) : nullptr;
}

// ---------------------------------------------------------------------------
// Real registration in steamclient's interface registry (InterfaceReg list,
// the list CreateInterface() walks).  Each SteamClient adapter gets its own
// node { InstantiateInterfaceFn, name, next }, so the client genuinely exposes
// SteamClient021..023 through Valve's own lookup; anything that enumerates the
// registry sees them like any built-in interface.
// ---------------------------------------------------------------------------
struct InterfaceRegNode { void* (__cdecl *create)(); const char* name; InterfaceRegNode* next; };
static const int kMaxReg = 8;
static InterfaceRegNode s_reg[kMaxReg];
static int  s_regIdx[kMaxReg];
static bool s_registered;

template <int N> static void* __cdecl RegCreate() { return CreateClientAdapter(s_regIdx[N]); }
static void* (__cdecl* const k_RegCreate[kMaxReg])() = {
    RegCreate<0>, RegCreate<1>, RegCreate<2>, RegCreate<3>, RegCreate<4>, RegCreate<5>, RegCreate<6>, RegCreate<7>,
};

int AdaptersRegisterInterfaces(void** head) {
    int n = 0;
    for (int i = 0; i < kNumAdapters && n < kMaxReg; i++) {
        if (!IsClientAdapter(i)) continue;
        if (!VtableFor(i)) { Log("registry: %s not registered (adapter incomplete)", k_Adapters[i].version); continue; }
        bool dup = false;
        for (InterfaceRegNode* p = (InterfaceRegNode*)*head; p; p = p->next)
            if (p->name && lstrcmpA(p->name, k_Adapters[i].version) == 0) { dup = true; break; }
        if (dup) continue;
        s_regIdx[n] = i;
        InterfaceRegNode* r = &s_reg[n];
        r->create = k_RegCreate[n];
        r->name   = k_Adapters[i].version;
        r->next   = (InterfaceRegNode*)*head;
        *head = r;                       // same prepend InterfaceReg::InterfaceReg() does
        Log("registry: %s registered", r->name);
        n++;
    }
    s_registered = n > 0;
    return n;
}

// Fallback path, only used if registration did not happen.
bool AdapterCreateInterface(const char* name, int* rc, void** out) {
    if (s_registered) return false;      // the registry entries handle it
    int idx = FindAdapter(name);
    if (idx < 0 || !IsClientAdapter(idx)) return false;
    *out = CreateClientAdapter(idx);
    if (rc) *rc = *out ? 0 : 1;
    return true;
}

bool AdapterIsKnown(const char* ver) {
    if (!ver) return false;
    if (FindAdapter(ver) >= 0 || TimelineIsKnown(ver)) return true;
    for (const char* k : k_KnownOld) if (lstrcmpA(k, ver) == 0) return true;
    return false;
}

bool AdaptersInit(ResolveFn resolveOrig, CreateInterfaceFn createOrig) {
    s_resolveOrig = resolveOrig;
    s_createOrig  = createOrig;
    InitializeCriticalSection(&s_lock);
    InitializeCriticalSection(&s_relLock);
    s_tlsBatch = TlsAlloc();
    LcrInit();
    if (!BuildThunks()) { Log("adapters: thunk allocation failed"); return false; }
    Log("adapters: %d interface versions available", kNumAdapters);
    return true;
}

void AdaptersShutdown() {
    if (s_resolveOrig) TimelineShutdown();
}

// ---------------------------------------------------------------------------
// Exports a v23 client provides (forwarded from steamclient_ext / steamclient64_ext)
// ---------------------------------------------------------------------------
extern "C" __declspec(dllexport) bool __cdecl Steam_IsKnownInterface(const char* pchVersion) {
    return AdapterIsKnown(pchVersion);
}
extern "C" __declspec(dllexport) void __cdecl Steam_NotifyMissingInterface(int hSteamPipe, const char* pchVersion) {
    Log("game reported missing interface %s (pipe %d)", pchVersion ? pchVersion : "(null)", hSteamPipe);
}
