#include <windows.h>
#include "shared.h"

void Log(const char* fmt, ...);

static ScShared* volatile s_sh;
static HANDLE s_mtx, s_map;
static INIT_ONCE s_once = INIT_ONCE_STATIC_INIT;

static BOOL CALLBACK InitShared(PINIT_ONCE, PVOID, PVOID*) {
    s_mtx = CreateMutexW(nullptr, FALSE, SC_SHARED_MUTEX);
    s_map = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, sizeof(ScShared), SC_SHARED_NAME);
    if (!s_mtx || !s_map) { Log("shared: create failed (%d)", (int)GetLastError()); return TRUE; }
    bool existed = GetLastError() == ERROR_ALREADY_EXISTS;
    ScShared* p = (ScShared*)MapViewOfFile(s_map, FILE_MAP_WRITE, 0, 0, sizeof(ScShared));
    if (!p) { Log("shared: map failed (%d)", (int)GetLastError()); return TRUE; }
    if (WaitForSingleObject(s_mtx, 5000) != WAIT_TIMEOUT) {
        if (p->magic != SC_SHARED_MAGIC || p->size != sizeof(ScShared)) {
            if (existed && p->magic) Log("shared: layout mismatch - reinitialising");
            ZeroMemory(p, sizeof(ScShared));
            p->magic = SC_SHARED_MAGIC; p->size = sizeof(ScShared);
        }
        ReleaseMutex(s_mtx);
    }
    s_sh = p;
    return TRUE;
}

ScShared* ScShared_Get() {
    InitOnceExecuteOnce(&s_once, InitShared, nullptr, nullptr);
    return s_sh;
}

bool ScShared_Lock() {
    if (!ScShared_Get()) return false;
    DWORD r = WaitForSingleObject(s_mtx, 2000);
    return r == WAIT_OBJECT_0 || r == WAIT_ABANDONED;
}
void ScShared_Unlock() { ReleaseMutex(s_mtx); }

ScUgcFile* ScUgcFile_Find(ScShared* s, uint64_t id) {
    for (int i = 0; i < SC_UGC_FILES; i++) if (s->ugcFiles[i].fileid == id && id) return &s->ugcFiles[i];
    return nullptr;
}
ScUgcFile* ScUgcFile_Slot(ScShared* s, uint64_t id) {
    ScUgcFile* f = ScUgcFile_Find(s, id);
    if (!f) {
        f = &s->ugcFiles[0];
        for (int i = 1; i < SC_UGC_FILES && f->fileid; i++)
            if (!s->ugcFiles[i].fileid || s->ugcFiles[i].seq < f->seq) f = &s->ugcFiles[i];
        ZeroMemory(f, sizeof(*f));
        f->fileid = id;
    }
    f->seq = ++s->seq;
    return f;
}
ScUgcExtra* ScUgcExtra_Find(ScShared* s, uint64_t id) {
    for (int i = 0; i < SC_UGC_EXTRAS; i++) if (s->ugcExtras[i].fileid == id && id) return &s->ugcExtras[i];
    return nullptr;
}
ScUgcExtra* ScUgcExtra_Slot(ScShared* s, uint64_t id) {
    ScUgcExtra* x = ScUgcExtra_Find(s, id);
    if (!x) {
        x = &s->ugcExtras[0];
        for (int i = 1; i < SC_UGC_EXTRAS && x->fileid; i++)
            if (!s->ugcExtras[i].fileid || s->ugcExtras[i].seq < x->seq) x = &s->ugcExtras[i];
        ZeroMemory(x, sizeof(*x));
        x->fileid = id;
    }
    x->seq = ++s->seq;
    return x;
}
