// timeline.cpp - ISteamTimeline 001..004 on the July 2023 client.
//
// In Valve's current client the adapters forward to IClientTimeline, whose
// server side (CClientTimeline in steam.exe) validates the arguments, hands out
// sequential event ids, and passes everything to the Game Recording UI; the two
// "recording exists" queries wait up to a second for that UI to answer.
//
// This client has no Game Recording, so the timeline lives here, in the game
// process, with the same validation rules, messages and id allocation:
//  - events, tooltip, game mode, the running game phase with its tags and
//    attributes are real per-process state;
//  - game phases that have a phase id are recorded per account and app in
//    userdata\<account>\<appid>\sc_ext_timeline.txt (start/end time), so
//    DoesGamePhaseRecordingExist can answer for phases of earlier sessions;
//  - DoesEventRecordingExist: no background or manual recording exists in this
//    client -> m_bRecordingExists = false (what Valve's client returns when
//    nothing was recorded);
//  - DoesGamePhaseRecordingExist: recording/clip fields 0 (no recordings), and
//    m_unScreenshotCount = the screenshots this client holds for the app that
//    were taken during that phase - the part of a phase's media this client has;
//  - OpenOverlayToGamePhase / OpenOverlayToTimelineEvent: this client has no
//    recording or timeline viewer to open -> capability absent (logged).
// Call results are posted through callresults.cpp (the game's own callback pump).
//
// V002/V003 never shipped in a public SDK; their layouts are Valve's
// CAdapterSteamTimeline002/003 and map onto the same methods the way Valve's
// do, including the beta methods Valve's client retired (accepted, no effect).

#include <windows.h>
#include <stdint.h>
#include "steam/steam_api.h"
#include "adapters.h"
#include "callresults.h"
#include "timeline.h"

#if defined(_WIN64)
#define THIS_PARAMS        void* self_
#define MCONV
#else
#define THIS_PARAMS        void* self_, void* edx_
#define MCONV              __fastcall   // == thiscall for the callee-cleanup stack args
#endif

static_assert(sizeof(SteamTimelineGamePhaseRecordingExists_t) == 88, "1.65a layout");
static_assert(sizeof(SteamTimelineEventRecordingExists_t) == 16, "1.65a layout");

static const uint32 kPriorityKeep = 1000000;   // UpdateRangeTimelineEvent: keep current priority
static const int    kStr = 128;                // Valve copies titles/descriptions/icons with 128-byte buffers

// ---------------------------------------------------------------------------
// state
// ---------------------------------------------------------------------------
struct TlEvent {
    TimelineEventHandle_t h; bool open; bool range;
    char title[kStr], desc[kStr], icon[kStr];
    uint32 prio; int clip;
    int64_t startMs; int32_t durMs;
};
struct TlTag  { char name[kStr], icon[kStr], group[kStr]; uint32 prio; };
struct TlAttr { char group[kStr], value[kStr]; uint32 prio; };

static CRITICAL_SECTION s_lock;
static bool  s_init;
static int   s_hUser, s_hPipe;
static uint64 s_nextId = 1;                   // CClientTimeline starts its counter at 1

static TlEvent* s_ev; static int s_evCount, s_evCap;
static char  s_tooltip[kStr]; static int64_t s_tooltipMs; static bool s_tooltipSet;
static int   s_mode;

static bool  s_phase;                          // a game phase is in progress
static uint32 s_phaseStart;                    // unix time
static char  s_phaseId[65];
static bool  s_phaseRecorded;                  // has a line in the phases file
static TlTag  s_tags[64];  static int s_tagCount;
static TlAttr s_attrs[64]; static int s_attrCount;
static ULONGLONG s_lastPersist;

// ---------------------------------------------------------------------------
// helpers
// ---------------------------------------------------------------------------
static int64_t NowMs() { return (int64_t)GetTickCount64(); }

typedef BOOLEAN (NTAPI *TimeTo1970_t)(PLARGE_INTEGER, PULONG);
static TimeTo1970_t s_timeTo1970;               // set in InitOnce (no CRT: no guarded local statics)
static uint32 FileTimeToUnix(const FILETIME& ft) {
    TimeTo1970_t f = s_timeTo1970;
    LARGE_INTEGER li; li.LowPart = ft.dwLowDateTime; li.HighPart = (LONG)ft.dwHighDateTime;
    ULONG s = 0;
    return (f && f(&li, &s)) ? (uint32)s : 0;
}
static uint32 NowUnix() { FILETIME ft; GetSystemTimeAsFileTime(&ft); return FileTimeToUnix(ft); }

static bool Empty(const char* s) { return !s || !*s; }

// strict UTF-8 (no overlongs, no surrogates, <= U+10FFFF)
static bool Utf8Valid(const char* str) {
    const unsigned char* s = (const unsigned char*)str;
    while (*s) {
        unsigned c = *s;
        if (c < 0x80) { s++; continue; }
        int n; unsigned cp, min;
        if      ((c & 0xE0) == 0xC0) { n = 1; cp = c & 0x1F; min = 0x80; }
        else if ((c & 0xF0) == 0xE0) { n = 2; cp = c & 0x0F; min = 0x800; }
        else if ((c & 0xF8) == 0xF0) { n = 3; cp = c & 0x07; min = 0x10000; }
        else return false;
        for (int i = 1; i <= n; i++) { if ((s[i] & 0xC0) != 0x80) return false; cp = (cp << 6) | (s[i] & 0x3F); }
        if (cp < min || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF)) return false;
        s += n + 1;
    }
    return true;
}

static void Copy(char* dst, const char* src, int cb) { lstrcpynA(dst, src ? src : "", cb); }

static void Warn(const char* msg) { Log("%s", msg); }

static uint64 NextId() { return s_nextId++; }

static const char* U64(uint64 v, char* out) {   // no 64-bit division helpers on x86
    static const uint64 p10[] = { 10000000000000000000ull, 1000000000000000000ull, 100000000000000000ull,
        10000000000000000ull, 1000000000000000ull, 100000000000000ull, 10000000000000ull, 1000000000000ull,
        100000000000ull, 10000000000ull, 1000000000ull, 100000000ull, 10000000ull, 1000000ull, 100000ull,
        10000ull, 1000ull, 100ull, 10ull, 1ull };
    char* o = out; bool started = false;
    for (uint64 p : p10) { int d = 0; while (v >= p) { v -= p; d++; } if (d || started || p == 1) { *o++ = (char)('0' + d); started = true; } }
    *o = 0; return out;
}

static TlEvent* FindEvent(TimelineEventHandle_t h) {
    for (int i = 0; i < s_evCount; i++) if (s_ev[i].h == h) return &s_ev[i];
    return nullptr;
}
static TlEvent* NewEvent() {
    if (s_evCount == s_evCap) {
        if (s_evCap >= 4096) {                        // keep the newest: drop the oldest finished event
            int v = 0;
            for (int i = 0; i < s_evCount; i++) if (!s_ev[i].open) { v = i; break; }
            MoveMemory(&s_ev[v], &s_ev[v + 1], (s_evCount - v - 1) * sizeof(TlEvent));
            s_evCount--;
        } else {
            int cap = s_evCap ? s_evCap * 2 : 64;
            TlEvent* n = (TlEvent*)(s_ev ? HeapReAlloc(GetProcessHeap(), 0, s_ev, cap * sizeof(TlEvent))
                                         : HeapAlloc(GetProcessHeap(), 0, cap * sizeof(TlEvent)));
            if (!n) return nullptr;
            s_ev = n; s_evCap = cap;
        }
    }
    TlEvent* e = &s_ev[s_evCount++];
    ZeroMemory(e, sizeof(*e));
    return e;
}

// ---------------------------------------------------------------------------
// recorded game phases: userdata\<account>\<appid>\sc_ext_timeline.txt
//   phase <start> <end> <pid> <phase id, \\ \n \r escaped>
// ---------------------------------------------------------------------------
// account/app are resolved once (over IPC) and cached: the exit path must not call into steamclient
static uint32 s_acct; static AppId_t s_app;
static bool s_exiting;
static bool PhasesPath(WCHAR* path, uint32* acctOut, AppId_t* appOut, bool mkdirs) {
    if ((!s_acct || !s_app) && !s_exiting) { s_acct = AdapterAccountID(s_hUser, s_hPipe); s_app = AdapterAppID(s_hUser, s_hPipe); }
    uint32 acct = s_acct; AppId_t app = s_app;
    if (acctOut) *acctOut = acct;
    if (appOut)  *appOut = app;
    if (!acct || !app) return false;
    wsprintfW(path, L"%suserdata\\%u", ScSteamRoot(), acct);
    if (mkdirs) CreateDirectoryW(path, nullptr);
    WCHAR t[32]; wsprintfW(t, L"\\%u", app); lstrcatW(path, t);
    if (mkdirs) CreateDirectoryW(path, nullptr);
    lstrcatW(path, L"\\sc_ext_timeline.txt");
    return true;
}

static char* ReadAll(const WCHAR* path, DWORD* len) {
    *len = 0;
    HANDLE f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return nullptr;
    DWORD sz = GetFileSize(f, nullptr), got = 0;
    char* buf = (sz != INVALID_FILE_SIZE && sz < (8u << 20)) ? (char*)HeapAlloc(GetProcessHeap(), 0, sz + 1) : nullptr;
    if (buf && ReadFile(f, buf, sz, &got, nullptr)) { buf[got] = 0; *len = got; }
    else if (buf) { HeapFree(GetProcessHeap(), 0, buf); buf = nullptr; }
    CloseHandle(f);
    return buf;
}

static void Escape(const char* in, char* out, int cb) {
    int n = 0;
    for (; *in && n < cb - 3; in++) {
        if (*in == '\\')      { out[n++] = '\\'; out[n++] = '\\'; }
        else if (*in == '\n') { out[n++] = '\\'; out[n++] = 'n'; }
        else if (*in == '\r') { out[n++] = '\\'; out[n++] = 'r'; }
        else out[n++] = *in;
    }
    out[n] = 0;
}
static void Unescape(const char* in, int len, char* out, int cb) {
    int n = 0;
    for (int i = 0; i < len && n < cb - 1; i++) {
        char c = in[i];
        if (c == '\\' && i + 1 < len) { c = in[++i]; c = c == 'n' ? '\n' : c == 'r' ? '\r' : c; }
        out[n++] = c;
    }
    out[n] = 0;
}

struct PhaseLine { uint32 start, end, pid; const char* id; int idLen; const char* line; int lineLen; };
// parse "phase <start> <end> <pid> <id>" ; returns false for anything else
static bool ParsePhase(const char* l, int len, PhaseLine* p) {
    if (len < 6 || l[0] != 'p' || l[1] != 'h' || l[2] != 'a' || l[3] != 's' || l[4] != 'e' || l[5] != ' ') return false;
    int i = 6; uint32 v[3];
    for (int k = 0; k < 3; k++) {
        uint32 x = 0; bool any = false;
        while (i < len && l[i] >= '0' && l[i] <= '9') { x = x * 10 + (uint32)(l[i] - '0'); i++; any = true; }
        if (!any || i >= len || l[i] != ' ') return false;
        v[k] = x; i++;
    }
    p->start = v[0]; p->end = v[1]; p->pid = v[2]; p->id = l + i; p->idLen = len - i;
    p->line = l; p->lineLen = len;
    return true;
}

static const int kMaxPhaseLines = 1000;

// rewrite the record of the running phase (end = now); called with s_lock held
static void PersistPhase() {
    if (!s_phase || !s_phaseId[0]) return;
    WCHAR path[MAX_PATH];
    if (!PhasesPath(path, nullptr, nullptr, true)) return;
    DWORD len; char* old = ReadAll(path, &len);
    char esc[160]; Escape(s_phaseId, esc, sizeof(esc));
    char mine[256];
    int mineLen = wsprintfA(mine, "phase %u %u %u %s\r\n", s_phaseStart, NowUnix(), GetCurrentProcessId(), esc);
    char* out = (char*)HeapAlloc(GetProcessHeap(), 0, len + mineLen + 16);
    if (!out) { if (old) HeapFree(GetProcessHeap(), 0, old); return; }
    // count kept lines first so the file stays bounded (oldest dropped)
    int lines = 0;
    for (DWORD i = 0; old && i < len; ) {
        DWORD e = i; while (e < len && old[e] != '\n') e++;
        int l = (int)(e - i); while (l && (old[i + l - 1] == '\r')) l--;
        PhaseLine p;
        if (ParsePhase(old + i, l, &p) && !(p.start == s_phaseStart && p.pid == GetCurrentProcessId())) lines++;
        i = e + 1;
    }
    int skip = lines >= kMaxPhaseLines ? lines - kMaxPhaseLines + 1 : 0, n = 0;
    for (DWORD i = 0; old && i < len; ) {
        DWORD e = i; while (e < len && old[e] != '\n') e++;
        int l = (int)(e - i); while (l && (old[i + l - 1] == '\r')) l--;
        PhaseLine p;
        if (ParsePhase(old + i, l, &p) && !(p.start == s_phaseStart && p.pid == GetCurrentProcessId())) {
            if (skip) skip--;
            else { CopyMemory(out + n, old + i, l); n += l; out[n++] = '\r'; out[n++] = '\n'; }
        }
        i = e + 1;
    }
    CopyMemory(out + n, mine, mineLen); n += mineLen;
    HANDLE f = CreateFileW(path, GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_ALWAYS, 0, nullptr);
    if (f != INVALID_HANDLE_VALUE) { DWORD w; WriteFile(f, out, n, &w, nullptr); CloseHandle(f); }
    else Log("timeline: cannot write %ls (%lu)", path, GetLastError());
    HeapFree(GetProcessHeap(), 0, out);
    if (old) HeapFree(GetProcessHeap(), 0, old);
    s_phaseRecorded = true;
    s_lastPersist = GetTickCount64();
}

// unix times of this app's screenshots (userdata\<account>\760\remote\<appid>\screenshots)
static uint32 ScreenshotTime(const WIN32_FIND_DATAW& fd) {
    const WCHAR* n = fd.cFileName; int d[14];
    bool named = true;
    for (int i = 0; i < 14; i++) { if (n[i] < L'0' || n[i] > L'9') { named = false; break; } d[i] = n[i] - L'0'; }
    if (named && n[14] == L'_') {                   // YYYYMMDDhhmmss_N.jpg, local time
        SYSTEMTIME lt = {}, ut;
        lt.wYear = (WORD)(d[0] * 1000 + d[1] * 100 + d[2] * 10 + d[3]); lt.wMonth = (WORD)(d[4] * 10 + d[5]);
        lt.wDay = (WORD)(d[6] * 10 + d[7]); lt.wHour = (WORD)(d[8] * 10 + d[9]);
        lt.wMinute = (WORD)(d[10] * 10 + d[11]); lt.wSecond = (WORD)(d[12] * 10 + d[13]);
        FILETIME ft;
        if (TzSpecificLocalTimeToSystemTime(nullptr, &lt, &ut) && SystemTimeToFileTime(&ut, &ft)) return FileTimeToUnix(ft);
    }
    return FileTimeToUnix(fd.ftCreationTime);
}

// the answer DoesGamePhaseRecordingExist gives for pchPhaseID; called with s_lock held
static void QueryPhase(const char* id, SteamTimelineGamePhaseRecordingExists_t* r) {
    if (s_phase && lstrcmpA(s_phaseId, id) == 0) PersistPhase();   // running phase: record it up to now
    WCHAR path[MAX_PATH]; uint32 acct; AppId_t app;
    if (!PhasesPath(path, &acct, &app, false)) return;
    struct Span { uint32 a, b; };
    Span spans[256]; int ns = 0;
    DWORD len; char* buf = ReadAll(path, &len);
    for (DWORD i = 0; buf && i < len; ) {
        DWORD e = i; while (e < len && buf[e] != '\n') e++;
        int l = (int)(e - i); while (l && buf[i + l - 1] == '\r') l--;
        PhaseLine p; char pid[80];
        if (ParsePhase(buf + i, l, &p)) {
            Unescape(p.id, p.idLen, pid, sizeof(pid));
            if (lstrcmpA(pid, id) == 0) {
                if (ns == 256) { MoveMemory(spans, spans + 1, sizeof(spans) - sizeof(Span)); ns--; }
                spans[ns].a = p.start; spans[ns].b = p.end < p.start ? p.start : p.end; ns++;
            }
        }
        i = e + 1;
    }
    if (buf) HeapFree(GetProcessHeap(), 0, buf);
    if (!ns) return;

    WCHAR dir[MAX_PATH];
    wsprintfW(dir, L"%suserdata\\%u\\760\\remote\\%u\\screenshots\\*.jpg", ScSteamRoot(), acct, app);
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW(dir, &fd);
    uint32 shots = 0;
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
            uint32 t = ScreenshotTime(fd);
            for (int k = 0; k < ns; k++) if (t + 1 >= spans[k].a && t <= spans[k].b + 1) { shots++; break; }
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    r->m_unScreenshotCount = shots;
}

static void InitOnce(int hUser, int hPipe) {
    if (!s_init) {
        s_timeTo1970 = (TimeTo1970_t)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlTimeToSecondsSince1970");
        InitializeCriticalSection(&s_lock);
        s_init = true;
    }
    if (!s_hUser) { s_hUser = hUser; s_hPipe = hPipe; }
}

// ===========================================================================
// the timeline (IClientTimeline semantics)
// ===========================================================================
static void T_SetTooltip(const char* desc, float dt) {
    if (Empty(desc)) { Warn("ISteamTimeline::SetTimelineTooltip requires the caller to provide a description"); return; }
    if (!Utf8Valid(desc)) { Warn("ISteamTimeline::SetTimelineTooltip received a description that does not appear to be valid UTF8"); return; }
    EnterCriticalSection(&s_lock);
    Copy(s_tooltip, desc, kStr); s_tooltipMs = NowMs() + (int64_t)(int32_t)(dt * 1000.f); s_tooltipSet = true;
    NextId();
    LeaveCriticalSection(&s_lock);
    Log("timeline: tooltip \"%s\"", s_tooltip);
}
static void T_ClearTooltip(float dt) {
    EnterCriticalSection(&s_lock);
    s_tooltip[0] = 0; s_tooltipMs = NowMs() + (int64_t)(int32_t)(dt * 1000.f); s_tooltipSet = false;
    NextId();
    LeaveCriticalSection(&s_lock);
    Log("timeline: tooltip cleared");
}
static void T_SetGameMode(int mode) {
    if (mode < k_ETimelineGameMode_Playing || mode >= k_ETimelineGameMode_Max) { Warn("Invalid ETimelineGameMode passed to SetTimelineGameMode()"); return; }
    EnterCriticalSection(&s_lock);
    s_mode = mode; NextId();
    LeaveCriticalSection(&s_lock);
    Log("timeline: game mode %d", mode);
}

static bool CheckEventStrings(const char* title, const char* desc, const char* icon) {
    if (Empty(icon) || Empty(title)) { Warn("ISteamTimeline::AddSimpleTimelineEvent requires the caller to provide an icon and a title"); return false; }
    if (!Utf8Valid(icon))  { Warn("ISteamTimeline::AddSimpleTimelineEvent received an icon name that does not appear to be valid UTF8"); return false; }
    if (!Utf8Valid(title)) { Warn("ISteamTimeline::AddSimpleTimelineEvent received a title that does not appear to be valid UTF8"); return false; }
    if (!Empty(desc) && !Utf8Valid(desc)) { Warn("ISteamTimeline::AddSimpleTimelineEvent received a description that does not appear to be valid UTF8"); return false; }
    return true;
}
static bool CheckPriority(uint32 prio) {
    if (prio <= k_unMaxTimelinePriority) return true;
    Log("ISteamTimeline: Priority must be less than or equal to k_unMaxTimelinePriority (%d)", (int)k_unMaxTimelinePriority);
    return false;
}

static TimelineEventHandle_t AddEvent(const char* title, const char* desc, const char* icon, uint32 prio,
                                      float start, float dur, int clip, bool range, bool open) {
    EnterCriticalSection(&s_lock);
    TlEvent* e = NewEvent();
    TimelineEventHandle_t h = 0;
    if (e) {
        h = e->h = NextId();
        e->open = open; e->range = range;
        Copy(e->title, title, kStr); Copy(e->desc, desc, kStr); Copy(e->icon, icon, kStr);
        e->prio = prio; e->clip = clip;
        e->startMs = NowMs() + (int64_t)(int32_t)(start * 1000.f);
        e->durMs = range && !open ? (int32_t)(dur * 1000.f) : 0;
    }
    LeaveCriticalSection(&s_lock);
    char id[24];
    Log("timeline: event %s %s \"%s\" (%s, priority %u, clip %d)", U64(h, id),
        open ? "started" : range ? "range" : "instant", title, icon, prio, clip);
    return h;
}

static TimelineEventHandle_t T_AddInstant(const char* title, const char* desc, const char* icon, uint32 prio, float start, int clip) {
    if (!CheckEventStrings(title, desc, icon) || !CheckPriority(prio)) return 0;
    return AddEvent(title, desc, icon, prio, start, 0.f, clip, false, false);
}
static TimelineEventHandle_t T_AddRange(const char* title, const char* desc, const char* icon, uint32 prio, float start, float dur, int clip) {
    if (!CheckEventStrings(title, desc, icon)) return 0;
    if (!(dur > 0.f)) { Warn("ISteamTimeline::AddRangeTimelineEvent duration must be positive"); return 0; }
    if (!CheckPriority(prio)) return 0;
    return AddEvent(title, desc, icon, prio, start, dur, clip, true, false);
}
static TimelineEventHandle_t T_StartRange(const char* title, const char* desc, const char* icon, uint32 prio, float start, int clip) {
    if (!CheckEventStrings(title, desc, icon) || !CheckPriority(prio)) return 0;
    return AddEvent(title, desc, icon, prio, start, 0.f, clip, true, true);
}
static void T_UpdateRange(TimelineEventHandle_t h, const char* title, const char* desc, const char* icon, uint32 prio, int clip) {
    if (!h) { Warn("ISteamTimeline::UpdateRangeTimelineEvent requires a valid event handle"); return; }
    if (icon  && !Utf8Valid(icon))  { Warn("ISteamTimeline::UpdateRangeTimelineEvent received an icon name that does not appear to be valid UTF8"); return; }
    if (title && !Utf8Valid(title)) { Warn("ISteamTimeline::UpdateRangeTimelineEvent received a title that does not appear to be valid UTF8"); return; }
    if (desc  && !Utf8Valid(desc))  { Warn("ISteamTimeline::UpdateRangeTimelineEvent received a description that does not appear to be valid UTF8"); return; }
    if (prio > k_unMaxTimelinePriority && prio != kPriorityKeep) { CheckPriority(prio); return; }
    EnterCriticalSection(&s_lock);
    TlEvent* e = FindEvent(h);
    bool ok = e && e->open;
    if (ok) {                                   // null = keep the current value
        if (title) Copy(e->title, title, kStr);
        if (desc)  Copy(e->desc, desc, kStr);
        if (icon)  Copy(e->icon, icon, kStr);
        if (prio != kPriorityKeep) e->prio = prio;
        if (clip != k_ETimelineEventClipPriority_Invalid) e->clip = clip;
    }
    LeaveCriticalSection(&s_lock);
    char id[24];
    if (ok) Log("timeline: event %s updated", U64(h, id));
    else Log("timeline: UpdateRangeTimelineEvent(%s) - not a range event in progress in this process", U64(h, id));
}
static void T_EndRange(TimelineEventHandle_t h, float endOffset) {
    EnterCriticalSection(&s_lock);
    TlEvent* e = FindEvent(h);
    bool ok = e && e->open;
    int32_t dur = 0;
    if (ok) {
        int64_t end = NowMs() + (int64_t)(int32_t)(endOffset * 1000.f);
        dur = end > e->startMs ? (int32_t)(end - e->startMs) : 0;
        e->open = false; e->durMs = dur;
    }
    LeaveCriticalSection(&s_lock);
    char id[24];
    if (ok) Log("timeline: event %s ended (%d ms)", U64(h, id), dur);
    else Log("timeline: EndRangeTimelineEvent(%s) - not a range event in progress in this process", U64(h, id));
}
static void T_Remove(TimelineEventHandle_t h) {
    EnterCriticalSection(&s_lock);
    TlEvent* e = FindEvent(h);
    if (e) { int i = (int)(e - s_ev); MoveMemory(&s_ev[i], &s_ev[i + 1], (s_evCount - i - 1) * sizeof(TlEvent)); s_evCount--; }
    LeaveCriticalSection(&s_lock);
    char id[24];
    Log("timeline: event %s %s", U64(h, id), e ? "removed" : "not found (handles are per game process)");
}

static SteamAPICall_t T_DoesEventRecordingExist(int hUser, int hPipe, TimelineEventHandle_t h) {
    SteamTimelineEventRecordingExists_t r; ZeroMemory(&r, sizeof(r));
    r.m_ulEventID = h;
    r.m_bRecordingExists = false;            // nothing is ever recorded by this client
    SteamAPICall_t c = LcrPost(hUser, hPipe, SteamTimelineEventRecordingExists_t::k_iCallback, &r, sizeof(r));
    char id[24]; Log("timeline: DoesEventRecordingExist(%s) -> no recording", U64(h, id));
    return c;
}

static void EndPhaseLocked() {
    if (!s_phase) return;
    PersistPhase();                          // no-op without a phase id
    s_phase = false; s_phaseId[0] = 0; s_phaseRecorded = false; s_tagCount = 0; s_attrCount = 0;
}
static void T_StartGamePhase() {
    EnterCriticalSection(&s_lock);
    EndPhaseLocked();
    s_phase = true; s_phaseStart = NowUnix();
    LeaveCriticalSection(&s_lock);
    Log("timeline: game phase started");
}
static void T_EndGamePhase() {
    EnterCriticalSection(&s_lock);
    bool was = s_phase;
    EndPhaseLocked();
    LeaveCriticalSection(&s_lock);
    Log("timeline: game phase %s", was ? "ended" : "end requested, none in progress");
}
static bool CheckPhaseID(const char* id) {
    if (Empty(id)) { Warn("ISteamTimeline::SetGamePhaseID requires the caller to provide phase ID"); return false; }
    if (!Utf8Valid(id)) { Warn("ISteamTimeline::SetGamePhaseID received a phase ID that does not appear to be valid UTF8"); return false; }
    int n = lstrlenA(id);
    if (n > (int)k_cchMaxPhaseIDLength) {
        Log("ISteamTimeline::SetGamePhaseID received a phase ID %u characters in length. The maximum length is %u characters.",
            n, (unsigned)k_cchMaxPhaseIDLength);
        return false;
    }
    return true;
}
static void T_SetGamePhaseID(const char* id) {
    if (!CheckPhaseID(id)) return;
    EnterCriticalSection(&s_lock);
    bool active = s_phase;
    if (active) { Copy(s_phaseId, id, sizeof(s_phaseId)); PersistPhase(); }
    LeaveCriticalSection(&s_lock);
    if (active) Log("timeline: game phase id \"%s\"", id);
    else Log("timeline: SetGamePhaseID(\"%s\") - no game phase in progress", id);
}
static SteamAPICall_t T_DoesGamePhaseRecordingExist(int hUser, int hPipe, const char* id) {
    if (!CheckPhaseID(id)) return k_uAPICallInvalid;
    SteamTimelineGamePhaseRecordingExists_t r; ZeroMemory(&r, sizeof(r));
    lstrcpynA(r.m_rgchPhaseID, id, sizeof(r.m_rgchPhaseID));
    EnterCriticalSection(&s_lock);
    QueryPhase(id, &r);                      // recording/clip fields stay 0: no recordings in this client
    LeaveCriticalSection(&s_lock);
    SteamAPICall_t c = LcrPost(hUser, hPipe, SteamTimelineGamePhaseRecordingExists_t::k_iCallback, &r, sizeof(r));
    Log("timeline: DoesGamePhaseRecordingExist(\"%s\") -> no recording, %u screenshot(s)", id, r.m_unScreenshotCount);
    return c;
}
static void T_AddGamePhaseTag(const char* name, const char* icon, const char* group, uint32 prio) {
    if (Empty(name)) { Warn("ISteamTimeline::AddGamePhaseTag requires the caller to provide a tag name"); return; }
    if (icon  && !Utf8Valid(icon))  { Warn("ISteamTimeline::AddGamePhaseTag received an icon name that does not appear to be valid UTF8"); return; }
    if (group && !Utf8Valid(group)) { Warn("ISteamTimeline::AddGamePhaseTag received a tag group that does not appear to be valid UTF8"); return; }
    if (!Utf8Valid(name))           { Warn("ISteamTimeline::AddGamePhaseTag received a tag name that does not appear to be valid UTF8"); return; }
    EnterCriticalSection(&s_lock);
    bool active = s_phase, added = false;
    if (active) {
        bool dup = false;
        for (int i = 0; i < s_tagCount; i++)
            if (!lstrcmpA(s_tags[i].name, name) && !lstrcmpA(s_tags[i].group, group ? group : "")) { s_tags[i].prio = prio; Copy(s_tags[i].icon, icon, kStr); dup = true; }
        if (!dup && s_tagCount < 64) {
            TlTag& t = s_tags[s_tagCount++];
            Copy(t.name, name, kStr); Copy(t.icon, icon, kStr); Copy(t.group, group, kStr); t.prio = prio;
            added = true;
        }
    }
    LeaveCriticalSection(&s_lock);
    if (active) Log("timeline: phase tag \"%s\" (group \"%s\", icon \"%s\", priority %u)%s", name, group ? group : "", icon ? icon : "", prio, added ? "" : " (updated)");
    else Log("timeline: AddGamePhaseTag(\"%s\") - no game phase in progress", name);
}
static void T_SetGamePhaseAttribute(const char* group, const char* value, uint32 prio) {
    if (Empty(group)) { Warn("ISteamTimeline::SetGamePhaseAttribute requires the caller to provide a group"); return; }
    if (!Utf8Valid(group)) { Warn("ISteamTimeline::SetGamePhaseAttribute received a group that does not appear to be valid UTF8"); return; }
    if (Empty(value)) { Warn("ISteamTimeline::SetGamePhaseAttribute requires the caller to provide an attribute value"); return; }
    if (!Utf8Valid(value)) { Warn("ISteamTimeline::SetGamePhaseAttribute received an attribute value that does not appear to be valid UTF8"); return; }
    EnterCriticalSection(&s_lock);
    bool active = s_phase;
    if (active) {
        TlAttr* a = nullptr;
        for (int i = 0; i < s_attrCount; i++) if (!lstrcmpA(s_attrs[i].group, group)) { a = &s_attrs[i]; break; }
        if (!a && s_attrCount < 64) { a = &s_attrs[s_attrCount++]; Copy(a->group, group, kStr); }
        if (a) { Copy(a->value, value, kStr); a->prio = prio; }   // only the last value is kept
    }
    LeaveCriticalSection(&s_lock);
    if (active) Log("timeline: phase attribute \"%s\" = \"%s\" (priority %u)", group, value, prio);
    else Log("timeline: SetGamePhaseAttribute(\"%s\") - no game phase in progress", group);
}
static void T_OpenOverlayToGamePhase(const char* id) {
    Log("timeline: OpenOverlayToGamePhase(\"%s\") - this client has no recording viewer to open (capability absent)", id ? id : "");
}
static void T_OpenOverlayToTimelineEvent(TimelineEventHandle_t h) {
    char id[24];
    Log("timeline: OpenOverlayToTimelineEvent(%s) - this client has no timeline viewer to open (capability absent)", U64(h, id));
}

// ===========================================================================
// interface objects
// ===========================================================================
struct TlObj { void** vtbl; int hUser, hPipe; };
static inline TlObj* O(void* p) { return (TlObj*)p; }

// ---- V004 (SDK 1.61 - 1.65a) and the shared methods ------------------------
static void MCONV V_SetTooltip(THIS_PARAMS, const char* d, float dt)  { T_SetTooltip(d, dt); }
static void MCONV V_ClearTooltip(THIS_PARAMS, float dt)               { T_ClearTooltip(dt); }
static void MCONV V_SetGameMode(THIS_PARAMS, ETimelineGameMode m)     { T_SetGameMode((int)m); }
static TimelineEventHandle_t MCONV V4_AddInstant(THIS_PARAMS, const char* t, const char* d, const char* i, uint32 p, float s, ETimelineEventClipPriority c)
    { return T_AddInstant(t, d, i, p, s, (int)c); }
static TimelineEventHandle_t MCONV V4_AddRange(THIS_PARAMS, const char* t, const char* d, const char* i, uint32 p, float s, float dur, ETimelineEventClipPriority c)
    { return T_AddRange(t, d, i, p, s, dur, (int)c); }
static TimelineEventHandle_t MCONV V4_StartRange(THIS_PARAMS, const char* t, const char* d, const char* i, uint32 p, float s, ETimelineEventClipPriority c)
    { return T_StartRange(t, d, i, p, s, (int)c); }
static void MCONV V4_UpdateRange(THIS_PARAMS, TimelineEventHandle_t h, const char* t, const char* d, const char* i, uint32 p, ETimelineEventClipPriority c)
    { T_UpdateRange(h, t, d, i, p, (int)c); }
static void MCONV V4_EndRange(THIS_PARAMS, TimelineEventHandle_t h, float e) { T_EndRange(h, e); }
static void MCONV V_Remove(THIS_PARAMS, TimelineEventHandle_t h)     { T_Remove(h); }
static SteamAPICall_t MCONV V_DoesEventRecordingExist(THIS_PARAMS, TimelineEventHandle_t h)
    { return T_DoesEventRecordingExist(O(self_)->hUser, O(self_)->hPipe, h); }
static void MCONV V_StartGamePhase(THIS_PARAMS)                      { T_StartGamePhase(); }
static void MCONV V_EndGamePhase(THIS_PARAMS)                        { T_EndGamePhase(); }
static void MCONV V_SetGamePhaseID(THIS_PARAMS, const char* id)      { T_SetGamePhaseID(id); }
static SteamAPICall_t MCONV V_DoesGamePhaseRecordingExist(THIS_PARAMS, const char* id)
    { return T_DoesGamePhaseRecordingExist(O(self_)->hUser, O(self_)->hPipe, id); }
static void MCONV V_AddGamePhaseTag(THIS_PARAMS, const char* n, const char* i, const char* g, uint32 p) { T_AddGamePhaseTag(n, i, g, p); }
static void MCONV V_SetGamePhaseAttribute(THIS_PARAMS, const char* g, const char* v, uint32 p)      { T_SetGamePhaseAttribute(g, v, p); }
static void MCONV V_OpenOverlayToGamePhase(THIS_PARAMS, const char* id)          { T_OpenOverlayToGamePhase(id); }
static void MCONV V_OpenOverlayToTimelineEvent(THIS_PARAMS, TimelineEventHandle_t h) { T_OpenOverlayToTimelineEvent(h); }

// ---- V001 (SDK 1.60): AddTimelineEvent(icon, title, description, ...) ------
// Valve: duration > 0 -> AddRangeTimelineEvent, else AddInstantaneousTimelineEvent
static void MCONV V1_AddTimelineEvent(THIS_PARAMS, const char* icon, const char* title, const char* desc, uint32 p,
                                      float start, float dur, ETimelineEventClipPriority c) {
    if (dur > 0.f) T_AddRange(title, desc, icon, p, start, dur, (int)c);
    else T_AddInstant(title, desc, icon, p, start, (int)c);
}

// ---- V002/V003 (beta SDKs) -------------------------------------------------
// slot 3: (title, description, icon, priority, start, duration, clip) -> handle
static TimelineEventHandle_t MCONV V2_AddTimelineEvent(THIS_PARAMS, const char* t, const char* d, const char* i, uint32 p,
                                                       float start, float dur, ETimelineEventClipPriority c) {
    return dur > 0.f ? T_AddRange(t, d, i, p, start, dur, (int)c) : T_AddInstant(t, d, i, p, start, (int)c);
}
// Beta methods Valve's client retired (its adapters accept them and do nothing,
// returning 0 where a handle is expected).  The dummy dwords keep the x86 stack
// cleanup identical to Valve's (ret 0x18 / ret 4 / ret 0xc / ret 0x10).
static TimelineEventHandle_t MCONV V2_Retired6H(THIS_PARAMS, uint32, uint32, uint32, uint32, uint32, uint32) { return 0; }
static TimelineEventHandle_t MCONV V2_Retired1H(THIS_PARAMS, uint32) { return 0; }
static void MCONV V2_Retired3(THIS_PARAMS, uint32, uint32, uint32) {}
static void MCONV V2_Retired6(THIS_PARAMS, uint32, uint32, uint32, uint32, uint32, uint32) {}
static void MCONV V2_Retired4(THIS_PARAMS, uint32, uint32, uint32, uint32) {}
// V002 slot 12: StartGamePhase with four (ignored) arguments
static void MCONV V2_StartGamePhase(THIS_PARAMS, uint32, uint32, uint32, uint32) { T_StartGamePhase(); }

static void* const k_V001[] = { (void*)V_SetTooltip, (void*)V_ClearTooltip, (void*)V1_AddTimelineEvent, (void*)V_SetGameMode };
static void* const k_V002[] = {
    (void*)V_SetTooltip, (void*)V_ClearTooltip, (void*)V_SetGameMode, (void*)V2_AddTimelineEvent,
    (void*)V2_Retired6H, (void*)V2_Retired1H, (void*)V2_Retired3, (void*)V_Remove,
    (void*)V2_Retired6, (void*)V2_Retired6, (void*)V2_Retired3, (void*)V_DoesEventRecordingExist,
    (void*)V2_StartGamePhase, (void*)V2_Retired4, (void*)V_EndGamePhase, (void*)V_SetGamePhaseID,
    (void*)V_DoesGamePhaseRecordingExist, (void*)V_AddGamePhaseTag, (void*)V_OpenOverlayToGamePhase, (void*)V_OpenOverlayToTimelineEvent };
static void* const k_V003[] = {
    (void*)V_SetTooltip, (void*)V_ClearTooltip, (void*)V_SetGameMode, (void*)V2_AddTimelineEvent,
    (void*)V2_Retired6H, (void*)V2_Retired1H, (void*)V2_Retired3, (void*)V_Remove,
    (void*)V2_Retired6, (void*)V2_Retired6, (void*)V2_Retired3, (void*)V_DoesEventRecordingExist,
    (void*)V_StartGamePhase, (void*)V_EndGamePhase, (void*)V_SetGamePhaseID, (void*)V_DoesGamePhaseRecordingExist,
    (void*)V_AddGamePhaseTag, (void*)V_SetGamePhaseAttribute, (void*)V_OpenOverlayToGamePhase, (void*)V_OpenOverlayToTimelineEvent };
static void* const k_V004[] = {
    (void*)V_SetTooltip, (void*)V_ClearTooltip, (void*)V_SetGameMode, (void*)V4_AddInstant,
    (void*)V4_AddRange, (void*)V4_StartRange, (void*)V4_UpdateRange, (void*)V4_EndRange,
    (void*)V_Remove, (void*)V_DoesEventRecordingExist, (void*)V_StartGamePhase, (void*)V_EndGamePhase,
    (void*)V_SetGamePhaseID, (void*)V_DoesGamePhaseRecordingExist, (void*)V_AddGamePhaseTag, (void*)V_SetGamePhaseAttribute,
    (void*)V_OpenOverlayToGamePhase, (void*)V_OpenOverlayToTimelineEvent };
static_assert(sizeof(k_V001) / sizeof(void*) == 4 && sizeof(k_V002) / sizeof(void*) == 20 &&
              sizeof(k_V003) / sizeof(void*) == 20 && sizeof(k_V004) / sizeof(void*) == 18, "Valve's vtable sizes");

struct TlVersion { const char* name; void* const* vt; };
static const TlVersion k_Versions[] = {
    { "STEAMTIMELINE_INTERFACE_V001", k_V001 }, { "STEAMTIMELINE_INTERFACE_V002", k_V002 },
    { "STEAMTIMELINE_INTERFACE_V003", k_V003 }, { "STEAMTIMELINE_INTERFACE_V004", k_V004 },
};

static TlObj s_objs[32]; static int s_objCount;

bool TimelineIsKnown(const char* ver) {
    if (!ver) return false;
    for (const TlVersion& v : k_Versions) if (lstrcmpA(v.name, ver) == 0) return true;
    return false;
}

bool TimelineResolve(int hUser, int hPipe, const char* ver, void** out) {
    const TlVersion* v = nullptr;
    for (const TlVersion& x : k_Versions) if (ver && lstrcmpA(x.name, ver) == 0) { v = &x; break; }
    if (!v) return false;
    *out = nullptr;
    if (!hUser || !hPipe) { Log("timeline: %s requested without a user", ver); return true; }
    InitOnce(hUser, hPipe);
    EnterCriticalSection(&s_lock);
    for (int i = 0; i < s_objCount; i++)
        if (s_objs[i].vtbl == (void**)v->vt && s_objs[i].hUser == hUser && s_objs[i].hPipe == hPipe) { *out = &s_objs[i]; break; }
    bool created = false;
    if (!*out && s_objCount < 32) {
        TlObj* o = &s_objs[s_objCount++];
        o->vtbl = (void**)v->vt; o->hUser = hUser; o->hPipe = hPipe;
        *out = o; created = true;
    }
    LeaveCriticalSection(&s_lock);
    if (created) Log("timeline: %s created (user %d, pipe %d)", ver, hUser, hPipe);
    return true;
}

void TimelinePump() {
    if (!s_init || !s_phase || !s_phaseRecorded) return;
    if (GetTickCount64() - s_lastPersist < 60000) return;
    EnterCriticalSection(&s_lock);
    PersistPhase();                           // keep the record current (crash / TerminateProcess)
    LeaveCriticalSection(&s_lock);
}

void TimelineShutdown() {
    if (!s_init || !s_phase || !s_phaseId[0]) return;
    if (!TryEnterCriticalSection(&s_lock)) return;   // owner thread may already be gone at exit
    s_exiting = true;
    PersistPhase();
    LeaveCriticalSection(&s_lock);
}
