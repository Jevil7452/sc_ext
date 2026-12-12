#!/usr/bin/env python3
"""Generate sc_ext adapter slot tables from Steamworks SDK headers.

Each adapter = (new version string, header SDK, iface class, base version, base SDK,
custom methods).  For each slot of the new vtable we emit either the slot index of
the same method in the base (old-client) vtable, or a custom implementation id.
Matching is by method name + overload occurrence; a method with the same name but a
different parameter count is NOT matched (it must be custom).  Any new-vtable method
that has neither a match nor a custom implementation aborts generation.
"""
import re, sys
sys.path.insert(0, '/home/claude/sdk')
from ifdiff import parse_dir

SDK = {}
def sdk(v):
    if v not in SDK: SDK[v] = parse_dir('/home/claude/sdk/s' + v)
    return SDK[v]

def nparams(p):
    p = p.strip()
    if p in ('', 'void'): return 0
    depth = 0; n = 1
    for c in p:
        if c in '(<': depth += 1
        elif c in ')>': depth -= 1
        elif c == ',' and depth == 0: n += 1
    return n

def keyed(methods):
    seen = {}; out = []
    for m in methods:
        k = (m['name'], nparams(m['params']))
        seen[k] = seen.get(k, 0) + 1
        out.append((k[0], k[1], seen[k]))
    return out

# (cname, version, header sdk, class, base version, base sdk, customs, drop)
ADAPTERS = [
    ('SteamClient021', 'SteamClient021', '159', 'ISteamClient', 'SteamClient020', '157', [], []),
    ('SteamClient022', 'SteamClient022', '159', 'ISteamClient', 'SteamClient020', '157', [], ['GetISteamGameSearch']),
    ('SteamClient023', 'SteamClient023', '165a', 'ISteamClient', 'SteamClient020', '157', [], []),
    ('SteamFriends018', 'SteamFriends018', '165a', 'ISteamFriends', 'SteamFriends017', '157', [], []),
    ('SteamUserStats013', 'STEAMUSERSTATS_INTERFACE_VERSION013', '165a', 'ISteamUserStats', 'STEAMUSERSTATS_INTERFACE_VERSION012', '157', [], []),
    # SteamUtils010 as of SDK 1.59-1.64 (DismissGamepadTextInput appended without a version bump)
    ('SteamUtils010x', 'SteamUtils010', '163', 'ISteamUtils', 'SteamUtils010', '157', ['DismissGamepadTextInput', 'GetAPICallResult', 'IsAPICallCompleted', 'GetAPICallFailureReason'], []),
    ('SteamUtils011', 'SteamUtils011', '165a', 'ISteamUtils', 'SteamUtils010', '157',
        ['DismissGamepadTextInput', 'IsRunningOnSteamHardware', 'GetSteamHardwareDefaultConfig', 'IsRunningUnderProton', 'GetAPICallResult', 'IsAPICallCompleted', 'GetAPICallFailureReason'], []),
    ('SteamMatchMakingServers003', 'SteamMatchMakingServers003', '165a', 'ISteamMatchmakingServers', 'SteamMatchMakingServers002', '157',
        ['ServerFriends', 'CancelServerQuery', 'GetServerDetails', 'PingServer', 'ReleaseRequest'], []),
    ('SteamNetworkingSockets013', 'SteamNetworkingSockets013', '165a', 'ISteamNetworkingSockets', 'SteamNetworkingSockets012', '157',
        ['SendMessages'], []),
    ('SteamInput007', 'SteamInput007', '165a', 'ISteamInput', 'SteamInput006', '157',
        ['Legacy_TriggerHapticPulse', 'Legacy_TriggerRepeatedHapticPulse'], []),
    ('SteamVideo007', 'STEAMVIDEO_INTERFACE_V007', '165a', 'ISteamVideo', 'STEAMVIDEO_INTERFACE_V002', '157', [], []),
    # phase 2 ---------------------------------------------------------------
    # STEAMAPPS_INTERFACE_VERSION008 as of SDK 1.60-1.63 (beta methods appended without a version bump)
    ('SteamApps008x', 'STEAMAPPS_INTERFACE_VERSION008', '163', 'ISteamApps', 'STEAMAPPS_INTERFACE_VERSION008', '157',
        ['GetNumBetas', 'GetBetaInfo:GetBetaInfo008', 'SetActiveBeta'], []),
    ('SteamApps009', 'STEAMAPPS_INTERFACE_VERSION009', '165a', 'ISteamApps', 'STEAMAPPS_INTERFACE_VERSION008', '157',
        ['GetNumBetas', 'GetBetaInfo:GetBetaInfo009', 'SetActiveBeta', 'SetGamePerformanceSetting', 'SetGameRenderResolution'], []),
    ('SteamRemotePlay003', 'STEAMREMOTEPLAY_INTERFACE_VERSION003', '163', 'ISteamRemotePlay', 'STEAMREMOTEPLAY_INTERFACE_VERSION002', '159',
        ['ShowRemotePlayTogetherUI', 'BEnableRemotePlayTogetherDirectInput', 'DisableRemotePlayTogetherDirectInput', 'GetInput',
         'SetMouseVisibility', 'SetMousePosition', 'CreateMouseCursor', 'SetMouseCursor'], []),
    ('SteamRemotePlay004', 'STEAMREMOTEPLAY_INTERFACE_VERSION004', '165a', 'ISteamRemotePlay', 'STEAMREMOTEPLAY_INTERFACE_VERSION002', '159',
        ['BSessionRemotePlayTogether', 'GetSessionGuestID', 'GetSmallSessionAvatar', 'GetMediumSessionAvatar', 'GetLargeSessionAvatar',
         'ShowRemotePlayTogetherUI', 'BEnableRemotePlayTogetherDirectInput', 'DisableRemotePlayTogetherDirectInput', 'GetInput',
         'SetMouseVisibility', 'SetMousePosition', 'CreateMouseCursor', 'SetMouseCursor'], []),
    # phase 3 ---------------------------------------------------------------
    # The old client's own STEAMUGC_INTERFACE_VERSION017 adapter has 90 slots: the 1.57
    # layout plus GetUserContentDescriptorPreferences - i.e. the 1.58a list with the
    # 2-argument SetItemTags (always custom below).
    ('SteamUGC018', 'STEAMUGC_INTERFACE_VERSION018', '158a', 'ISteamUGC', 'STEAMUGC_INTERFACE_VERSION017', '158a',
        ['StartItemUpdate', 'SetItemTags'], []),
    # 019 never shipped in a public SDK; layout taken from Valve's CAdapterSteamUGC019
    # (= 018 with SetAdminQuery inserted at 33, 1.60 SteamUGCDetails_t).
    ('SteamUGC019', 'STEAMUGC_INTERFACE_VERSION019', '158a', 'ISteamUGC', 'STEAMUGC_INTERFACE_VERSION017', '158a',
        ['StartItemUpdate', 'SetItemTags', 'SetAdminQuery', 'GetQueryUGCResult'], [],
        [(33, {'name': 'SetAdminQuery', 'params': 'UGCUpdateHandle_t handle, bool bAdminQuery', 'ret': 'bool'})]),
    ('SteamUGC020', 'STEAMUGC_INTERFACE_VERSION020', '160', 'ISteamUGC', 'STEAMUGC_INTERFACE_VERSION017', '158a',
        ['StartItemUpdate', 'SetItemTags', 'SetAdminQuery', 'GetQueryUGCResult', 'GetNumSupportedGameVersions',
         'GetSupportedGameVersionData', 'SetRequiredGameVersions'], []),
    # 021 as of SDK 1.64+ (3 methods appended without a version bump)
    ('SteamUGC021', 'STEAMUGC_INTERFACE_VERSION021', '165a', 'ISteamUGC', 'STEAMUGC_INTERFACE_VERSION017', '158a',
        ['StartItemUpdate', 'SetItemTags', 'SetAdminQuery', 'GetQueryUGCResult', 'GetNumSupportedGameVersions',
         'GetSupportedGameVersionData', 'SetRequiredGameVersions', 'GetNumSubscribedItems', 'GetSubscribedItems',
         'SetItemsDisabledLocally', 'SetSubscriptionsLoadOrder', 'MarkDownloadedItemAsUnused', 'GetNumDownloadedItems',
         'GetDownloadedItems'], []),]

def build(entry):
    cname, ver, hv, cls, bver, bv, customs, drop = entry[:8]
    inserts = entry[8] if len(entry) > 8 else []
    cmap = {}
    for c in customs:
        n, _, impl = c.partition(':'); cmap[n] = impl or n
    customs = list(cmap)
    new = [m for m in sdk(hv)[cls]['methods'] if m['name'] not in drop]
    for idx, m in inserts: new.insert(idx, m)
    old = sdk(bv)[cls]['methods']
    nk, ok = keyed(new), keyed(old)
    slots, cust_used = [], []
    for i, (m, k) in enumerate(zip(new, nk)):
        if m['name'] in customs:
            slots.append(('C', cmap[m['name']], m)); cust_used.append(m['name']); continue
        if k in ok:
            slots.append(('F', ok.index(k), m)); continue
        raise SystemExit(f"{cname}: slot {i} {m['name']}({m['params']}) has no base match and no custom impl")
    for c in customs:
        if c not in cust_used: raise SystemExit(f"{cname}: custom {c} not in new vtable")
    return cname, ver, bver, slots

# old-vtable methods called by custom implementations: (define, sdk, class, method, overload#)
OLD_SLOTS = [
    ('OLD_Utils010_IsSteamRunningOnSteamDeck', '157', 'ISteamUtils', 'IsSteamRunningOnSteamDeck', 1),
    ('OLD_MMS002_CancelServerQuery', '157', 'ISteamMatchmakingServers', 'CancelServerQuery', 1),
    ('OLD_NetSockets012_SendMessages', '157', 'ISteamNetworkingSockets', 'SendMessages', 1),
    ('OLD_Input006_Legacy_TriggerHapticPulse', '157', 'ISteamInput', 'Legacy_TriggerHapticPulse', 1),
    ('OLD_Input006_Legacy_TriggerRepeatedHapticPulse', '157', 'ISteamInput', 'Legacy_TriggerRepeatedHapticPulse', 1),
    ('OLD_UserStats012_RequestCurrentStats', '157', 'ISteamUserStats', 'RequestCurrentStats', 1),
    ('OLD_Friends017_GetFriendCount', '157', 'ISteamFriends', 'GetFriendCount', 1),
    ('OLD_Friends017_GetFriendByIndex', '157', 'ISteamFriends', 'GetFriendByIndex', 1),
    ('OLD_Friends017_GetFriendGamePlayed', '157', 'ISteamFriends', 'GetFriendGamePlayed', 1),
    ('OLD_Friends017_GetFriendPersonaName', '157', 'ISteamFriends', 'GetFriendPersonaName', 1),
    ('OLD_Friends017_GetSmallFriendAvatar', '157', 'ISteamFriends', 'GetSmallFriendAvatar', 1),
    ('OLD_Friends017_GetMediumFriendAvatar', '157', 'ISteamFriends', 'GetMediumFriendAvatar', 1),
    ('OLD_Friends017_GetLargeFriendAvatar', '157', 'ISteamFriends', 'GetLargeFriendAvatar', 1),
    ('OLD_Apps008_GetDLCCount', '157', 'ISteamApps', 'GetDLCCount', 1),
    ('OLD_RemotePlay002_GetSessionSteamID', '159', 'ISteamRemotePlay', 'GetSessionSteamID', 1),
    ('OLD_RemotePlay002_BStartRemotePlayTogether', '159', 'ISteamRemotePlay', 'BStartRemotePlayTogether', 1),
    ('OLD_UGC017_StartItemUpdate', '157', 'ISteamUGC', 'StartItemUpdate', 1),
    ('OLD_UGC017_SetItemTags', '157', 'ISteamUGC', 'SetItemTags', 1),
    ('OLD_UGC017_GetQueryUGCResult', '157', 'ISteamUGC', 'GetQueryUGCResult', 1),
    ('OLD_UGC017_GetNumSubscribedItems', '157', 'ISteamUGC', 'GetNumSubscribedItems', 1),
    ('OLD_UGC017_GetSubscribedItems', '157', 'ISteamUGC', 'GetSubscribedItems', 1),
    ('OLD_MMS002_GetServerDetails', '157', 'ISteamMatchmakingServers', 'GetServerDetails', 1),
    ('OLD_MMS002_PingServer', '157', 'ISteamMatchmakingServers', 'PingServer', 1),
    ('OLD_MMS002_ReleaseRequest', '157', 'ISteamMatchmakingServers', 'ReleaseRequest', 1),
    ('OLD_Utils010_GetAPICallResult', '157', 'ISteamUtils', 'GetAPICallResult', 1),
    ('OLD_Utils010_GetAppID', '157', 'ISteamUtils', 'GetAppID', 1),
    ('OLD_Utils010_IsAPICallCompleted', '157', 'ISteamUtils', 'IsAPICallCompleted', 1),
    ('OLD_Utils010_GetAPICallFailureReason', '157', 'ISteamUtils', 'GetAPICallFailureReason', 1),
    ('OLD_User_GetSteamID', '157', 'ISteamUser', 'GetSteamID', 1),
]

def old_slot(v, cls, name, occ):
    n = 0
    for i, m in enumerate(sdk(v)[cls]['methods']):
        if m['name'] == name:
            n += 1
            if n == occ: return i, m
    raise SystemExit(f'old slot {cls}::{name} not found')

def main(out):
    lines = ['// GENERATED by gen_tables.py from Steamworks SDK headers - do not edit', '#pragma once', '']
    allc = []
    for e in ADAPTERS:
        cname, ver, bver, slots = build(e)
        lines.append(f'// {ver}  <-  {bver}   ({len(slots)} slots)')
        lines.append(f'static const SlotDef k_{cname}[{len(slots)}] = {{')
        for i, (kind, v, m) in enumerate(slots):
            if kind == 'F':
                lines.append(f'    {{ {v:3d}, 0 }}, // {i:3d} {m["name"]}')
            else:
                lines.append(f'    {{  -1, "{v}" }}, // {i:3d} {m["name"]}({" ".join(m["params"].split())}) -> custom')
        lines.append('};')
        allc.append((cname, ver, bver, len(slots)))
        print(f'{cname:28s} {len(slots):3d} slots, customs: {[s[1] for s in slots if s[0]=="C"]}')
    lines.append('')
    for d, v, cls, name, occ in OLD_SLOTS:
        i, m = old_slot(v, cls, name, occ)
        lines.append(f'#define {d:52s} {i:3d}  // {m["ret"]} {name}({" ".join(m["params"].split())})')
    lines.append('')
    lines.append('static const AdapterDef k_Adapters[] = {')
    for cname, ver, bver, n in allc:
        lines.append(f'    {{ "{ver}", "{bver}", k_{cname}, {n} }},')
    lines.append('};')
    open(out, 'w').write('\n'.join(lines) + '\n')

if __name__ == '__main__':
    main(sys.argv[1])
