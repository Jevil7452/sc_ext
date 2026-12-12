#pragma once
// ISteamTimeline (STEAMTIMELINE_INTERFACE_V001..V004) for the July 2023 client,
// which predates Game Recording entirely (see timeline.cpp).

bool TimelineResolve(int hUser, int hPipe, const char* ver, void** out);   // true = version handled
bool TimelineIsKnown(const char* ver);
void TimelinePump();          // game callback pump: keeps the running phase's record current
void TimelineShutdown();      // process exit: closes the running phase's record
