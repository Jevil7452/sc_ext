// callresults.cpp - call results produced inside the game process (see callresults.h)
#include <windows.h>
#include <stdint.h>
#include "steam/steam_api.h"
#include "callresults.h"
#include "adapters.h"

// Handles carry a tag so a handle whose result was already consumed is still
// recognised as ours (and reported as gone instead of being sent to steam.exe).
static const uint64_t kTag = 0x5C00000000000000ull, kTagMask = 0xFF00000000000000ull;

struct Rec {
    uint64_t h; int pipe, user, cb, size; uint8_t* data;
    bool announced;
};
static const int kMaxRecs = 256;
static Rec  s_recs[kMaxRecs];
static int  s_count;
static uint32_t s_counter;
static CRITICAL_SECTION s_lock;
static bool s_init;

// one SteamAPICallCompleted_t handed out per pipe until Steam_FreeLastCallback
struct Outstanding { int pipe; bool active; SteamAPICallCompleted_t msg; };
static Outstanding s_out[8];

void LcrInit() {
    if (s_init) return;
    InitializeCriticalSection(&s_lock);
    s_init = true;
}

static void FreeRec(int i) {
    if (s_recs[i].data) HeapFree(GetProcessHeap(), 0, s_recs[i].data);
    s_recs[i] = s_recs[--s_count];
}

static int FindRec(uint64_t h) {
    for (int i = 0; i < s_count; i++) if (s_recs[i].h == h) return i;
    return -1;
}

uint64_t LcrPost(int hUser, int hPipe, int iCallback, const void* data, int size) {
    if (!s_init) return 0;
    uint8_t* copy = (uint8_t*)HeapAlloc(GetProcessHeap(), 0, size > 0 ? size : 1);
    if (!copy) return 0;
    CopyMemory(copy, data, size);
    EnterCriticalSection(&s_lock);
    if (s_count == kMaxRecs) {
        // the game never collected these: drop the oldest announced one
        int victim = 0;
        for (int i = 0; i < s_count; i++) if (s_recs[i].announced) { victim = i; break; }
        Log("callresults: dropping uncollected call result (callback %d)", s_recs[victim].cb);
        FreeRec(victim);
    }
    if (++s_counter == 0) s_counter = 1;
    uint64_t h = kTag | ((uint64_t)(GetCurrentProcessId() & 0xFFFFFF) << 32) | s_counter;
    Rec& r = s_recs[s_count++];
    r.h = h; r.pipe = hPipe; r.user = hUser; r.cb = iCallback; r.size = size; r.data = copy; r.announced = false;
    LeaveCriticalSection(&s_lock);
    return h;
}

static bool IsTagged(uint64_t h) {
    return (h & kTagMask) == kTag && ((h >> 32) & 0xFFFFFF) == (GetCurrentProcessId() & 0xFFFFFF);
}

int LcrGetResult(uint64_t h, void* buf, int cub, int iCallback, bool* failed) {
    if (!s_init || !IsTagged(h)) return -1;
    EnterCriticalSection(&s_lock);
    int i = FindRec(h), r = 0;
    if (i < 0) {
        if (failed) *failed = true;                       // already collected / unknown
    } else if (s_recs[i].cb != iCallback || cub < s_recs[i].size || !buf) {
        Log("callresults: GetAPICallResult mismatch (callback %d size %d, asked %d size %d)",
            s_recs[i].cb, s_recs[i].size, iCallback, cub);
        if (failed) *failed = true;
    } else {
        CopyMemory(buf, s_recs[i].data, s_recs[i].size);
        if (cub > s_recs[i].size) ZeroMemory((uint8_t*)buf + s_recs[i].size, cub - s_recs[i].size);
        if (failed) *failed = false;
        FreeRec(i);
        r = 1;
    }
    LeaveCriticalSection(&s_lock);
    return r;
}

int LcrIsCompleted(uint64_t h, bool* failed) {
    if (!s_init || !IsTagged(h)) return -1;
    EnterCriticalSection(&s_lock);
    bool have = FindRec(h) >= 0;
    LeaveCriticalSection(&s_lock);
    if (failed) *failed = false;
    return have ? 1 : 0;
}

int LcrFailureReason(uint64_t h) {
    if (!s_init || !IsTagged(h)) return -2;
    EnterCriticalSection(&s_lock);
    bool have = FindRec(h) >= 0;
    LeaveCriticalSection(&s_lock);
    return have ? k_ESteamAPICallFailureNone : k_ESteamAPICallFailureInvalidHandle;
}

bool LcrNextCallback(int hPipe, void* callbackMsg) {
    if (!s_init || !s_count || !callbackMsg) return false;
    bool got = false;
    EnterCriticalSection(&s_lock);
    Outstanding* o = nullptr;
    for (Outstanding& x : s_out) if (x.pipe == hPipe) { o = &x; break; }
    if (!o) for (Outstanding& x : s_out) if (!x.active) { o = &x; break; }
    if (o && !o->active) {
        for (int i = 0; i < s_count; i++) {
            Rec& r = s_recs[i];
            if (r.pipe != hPipe || r.announced) continue;
            r.announced = true;
            o->pipe = hPipe; o->active = true;
            o->msg.m_hAsyncCall = r.h; o->msg.m_iCallback = r.cb; o->msg.m_cubParam = (uint32)r.size;
            CallbackMsg_t* m = (CallbackMsg_t*)callbackMsg;
            m->m_hSteamUser = r.user;
            m->m_iCallback  = SteamAPICallCompleted_t::k_iCallback;
            m->m_pubParam   = (uint8*)&o->msg;
            m->m_cubParam   = (int)sizeof(o->msg);
            got = true;
            break;
        }
    }
    LeaveCriticalSection(&s_lock);
    return got;
}

bool LcrFreeLastCallback(int hPipe) {
    if (!s_init) return false;
    bool mine = false;
    EnterCriticalSection(&s_lock);
    for (Outstanding& x : s_out) if (x.active && x.pipe == hPipe) { x.active = false; mine = true; break; }
    LeaveCriticalSection(&s_lock);
    return mine;
}
