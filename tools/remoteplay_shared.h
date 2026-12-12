#pragma once
// Remote Play session snapshot shared between sc_ext in steam.exe (writer) and
// sc_ext in games (reader).
//
// The July 2023 client keeps, per Remote Play session, the RemotePlayPlayer_t
// { CSteamID, guest ID } it was created for, but its IClientRemotePlay IPC
// interface has no method that returns the guest ID (GetSessionGuestID came
// later).  steam.exe publishes the session table here every time its
// IClientRemotePlay::GetSessionSteamID runs; a game calls that over IPC first
// (so the table is current when the call returns) and then reads it.
#include <stdint.h>

#define SC_RP_SHARED_NAME L"Local\\sc_ext_remoteplay_v1"

struct ScRpSession {
    uint32_t sessionID;
    uint32_t guestID;
    uint64_t steamID;
    uint8_t  remotePlayTogether;
    uint8_t  visible;
    uint8_t  pad[6];
};

struct ScRpShared {
    volatile long seq;          // seqlock: odd while the writer is updating
    uint32_t      count;
    ScRpSession   s[32];
};
