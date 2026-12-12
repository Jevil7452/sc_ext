#pragma once
// Interface to the adapter module (adapters.cpp) from sc_ext.cpp

typedef void* (__cdecl *ResolveFn)(int hUser, int hPipe, const char* ver, const char* prefix);
typedef void* (__cdecl *CreateInterfaceFn)(const char* name, int* rc);

void Log(const char* fmt, ...);

bool AdaptersInit(ResolveFn resolveOrig, CreateInterfaceFn createOrig);
bool AdapterResolve(int hUser, int hPipe, const char* ver, const char* prefix, void** out);
bool AdapterCreateInterface(const char* name, int* rc, void** out);
bool AdapterIsKnown(const char* ver);
int  AdaptersRegisterInterfaces(void** interfaceRegHead);
void AdaptersPump(int hPipe);

// shared with sc_ext.cpp
typedef bool (*OldCallResultFn)(void* ctx, void* buf, int cub, bool* failed);
int  AdapterGetAPICallResult(int iCallback, void* buf, int cub, bool* failed, OldCallResultFn old, void* ctx); // -1 = not handled
void AdaptersParseObserve(void* msg, const void* data, int size);
void AdaptersSetGmsVtable(void* vt);
const wchar_t* ScSteamRoot();       // Steam root with trailing backslash (sc_ext.cpp)
void AdaptersShutdown();            // DLL_PROCESS_DETACH (process exit)

// for timeline.cpp
unsigned int AdapterAccountID(int hUser, int hPipe);   // 0 = unknown
unsigned int AdapterAppID(int hUser, int hPipe);       // 0 = unknown
