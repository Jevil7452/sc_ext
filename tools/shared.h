#pragma once
// State shared between sc_ext in steam.exe and sc_ext in games (one named,
// pagefile-backed section; one named mutex).  Everything here describes data
// the July 2023 client has no IPC method for:
//
//   ugcFiles   steam.exe -> games   per-item data from Workshop responses the
//                                    old client drops (64-bit file size,
//                                    author snapshots = supported game versions)
//   ugcExtras  games -> steam.exe   item-update fields the old client cannot
//                                    send (allow_admin_tags, game_branch_min/max)
//   adminQ     games -> steam.exe   query handles marked SetAdminQuery(true)
//   markUnused games <-> steam.exe  MarkDownloadedItemAsUnused requests/results
//   overlay    games -> steam.exe   process that last changed overlay state
#include <stdint.h>

#define SC_SHARED_NAME  L"Local\\sc_ext_shared_v1"
#define SC_SHARED_MUTEX L"Local\\sc_ext_shared_mtx_v1"
#define SC_SHARED_MAGIC 0x31435853u   // "SXC1"

#define SC_BRANCH_MAX   64

struct ScUgcSnap  { uint32_t timestamp; char min[SC_BRANCH_MAX]; char max[SC_BRANCH_MAX]; };
struct ScUgcFile  { uint64_t fileid; uint64_t fileSize; uint32_t nSnap; uint32_t seq; ScUgcSnap snap[8]; };
struct ScUgcExtra { uint64_t fileid; uint32_t flags; uint32_t seq; uint32_t adminTags; char min[SC_BRANCH_MAX]; char max[SC_BRANCH_MAX]; };
enum { SC_EXTRA_ADMINTAGS = 1, SC_EXTRA_BRANCHES = 2 };
struct ScAdminQ   { uint64_t handle; uint32_t admin; uint32_t seq; };
struct ScMarkUnused { uint32_t state; uint32_t appid; uint64_t fileid; uint32_t result; uint32_t pid; };   // state 0 free, 1 pending, 2 done
struct ScOverlay  { uint32_t appid; uint32_t pid; uint32_t active; uint32_t seq; };

#define SC_UGC_FILES   512
#define SC_UGC_EXTRAS  64
#define SC_ADMINQ      128
#define SC_MARKUNUSED  16
#define SC_OVERLAY     32

struct ScShared {
    uint32_t     magic, size;
    uint32_t     seq;
    ScUgcFile    ugcFiles[SC_UGC_FILES];
    ScUgcExtra   ugcExtras[SC_UGC_EXTRAS];
    ScAdminQ     adminQ[SC_ADMINQ];
    ScMarkUnused markUnused[SC_MARKUNUSED];
    ScOverlay    overlay[SC_OVERLAY];
};

// shared.cpp
ScShared* ScShared_Get();          // creates or opens; nullptr on failure
bool      ScShared_Lock();         // true if locked (must call ScShared_Unlock)
void      ScShared_Unlock();

// helpers (call with the lock held)
ScUgcFile*  ScUgcFile_Find(ScShared* s, uint64_t fileid);
ScUgcFile*  ScUgcFile_Slot(ScShared* s, uint64_t fileid);       // find or recycle oldest
ScUgcExtra* ScUgcExtra_Find(ScShared* s, uint64_t fileid);
ScUgcExtra* ScUgcExtra_Slot(ScShared* s, uint64_t fileid);
