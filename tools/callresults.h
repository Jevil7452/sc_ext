#pragma once
// Call results produced inside the game process, for APIs the old client has no
// server side for (ISteamTimeline).  They are announced through the game's own
// callback pump as SteamAPICallCompleted_t (exactly like a call result coming
// from steam.exe) and retrieved through Steam_GetAPICallResult /
// ISteamUtils::GetAPICallResult, so CCallResult<> and polling both work.
#include <stdint.h>

void     LcrInit();
uint64_t LcrPost(int hUser, int hPipe, int iCallback, const void* data, int size);

// -1 = not a local call result (fall through to the old client)
int  LcrGetResult(uint64_t h, void* buf, int cub, int iCallback, bool* failed);
int  LcrIsCompleted(uint64_t h, bool* failed);
int  LcrFailureReason(uint64_t h);      // ESteamAPICallFailure, or -2 = not local

// game callback pump (Steam_BGetCallback / Steam_FreeLastCallback)
bool LcrNextCallback(int hPipe, void* callbackMsg);
bool LcrFreeLastCallback(int hPipe);
