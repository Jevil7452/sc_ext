# Steam 2023 client runtime extension (sc_ext)

**Target client:** the frozen July 2023 Steam client (build 1689034492), 32- and 64-bit.

sc_ext.dll (steam.exe and 32-bit games) / sc_ext64.dll (64-bit games) bring back the classic VGui client's features natively on the 2023 client - rebuilt from what the 2023 SteamUI.dll / steamclient.dll still contain (their classes, .layout/.res files and strings), one element at a time. No UI files or code from older clients are loaded, and the login components are not touched. Everything is patched in memory only, after its bytes are checked; a different build logs a "mismatch" line and is left alone.

**Settings:** steam_root\sc_ext.ini (sc_ext_override.ini, if present, wins key by key).

Options marked "NOT in the original client" add something no Valve client had; they are off by default (except vgui_library_workshop_fill). "with -vgui" = only in the classic VGui main window (forced by default through force_args).

## FEATURES

*setting, default - details in the sections below*

**Client core, games and the network**

- Steam API v23: current SteamClient / interface versions for current-SDK games (adapters, register_interfaces, client_exports, steamui_api_version - all on)

- ZSTD depot chunks: updated games download again (zstd=1; needs libzstd.dll). If libzstd.dll is missing, is a 64-bit build, or cannot be loaded, a warning box says so at startup (zstd_missing_warning=1), as those downloads would stop partway and never finish. It is shown from its own thread, so Steam starts behind it. Log: "zstd: ... is not there", "... is a 64-bit build", "failed to load ...". Game servers that download Workshop items themselves (e.g. Project Zomboid's hosted server, a 64-bit java.exe) do it through their own steamclient, so sc_ext unpacks zstd chunks there too (new, untested); a 64-bit one needs libzstd64.dll (the 64-bit libzstd.dll, renamed) - no box for it, only the log line in that process.

- Workshop downloads: retired UGC details request bridged to Cloud.GetFileDetails (ugc_bridge=1)

- Private betas: access-code branches show and download again (private_betas=1)
- Workshop items removed on the server side kept on disk (workshop_keep_removed_items=0; 1 = items Steam reports as gone, 2 = also items that leave your subscriptions)

- Game servers started by a game get sc_ext's steamclient, not Steam's own 2023 copy from PATH - Project Zomboid's hosted server (strip_steam_path=ProjectZomboid64.exe ProjectZomboid32.exe; confirmed fix)

- SteamStub games, CS:GO and GTA V (Legacy and Enhanced): started with the original steamclient so they don't fail with "load error 3:0000065432" or, in CS:GO's Trusted Mode, "Failed to connect with local Steam Client process" (redirect_skip_steamstub=1, redirect_exclude=csgo.exe PlayGTAV.exe GTA5.exe GTA5_BE.exe GTA5_Enhanced.exe GTA5_Enhanced_BE.exe)

- Newer steamwebhelper (CEF 126): message numbers translated for the 2023 client, in Steam and the overlay (cef_command_map=1, overlay_cef_command_map=1); web page file dialogs (uploading an avatar, attaching a file) work again (new, untested)

- A new web view's first page (the install EULA, the first Store page) sent again when the browser does not answer (html_first_load_retry=1, a fix)
- Pages opened with POST data (the install EULA) posted by a form instead, so newer webhelpers load them (html_post_fix=1, a fix - being tested)
- The install EULA without the store's header and menu bar (html_eula_hide_store_header=0)

**Startup switches**

- -vgui -nofriendsui forced: classic main window and Friends (force_args)

- -oldbigpicture: the old tenfoot Big Picture (old_bigpicture=1)

- -no-browser: the native "browser disabled" page; the webhelper is stopped once Steam is up; games' in-game browsers per AppID (no_browser=0, no_browser_webhelper_delay=5, no_browser_game_browser_default=init and _override_null/_init/_webhelper; being tested)

- -no-browser: pages that would open in Steam's browser open in the default web browser instead (no_browser_external_links=0, not in any client); in the in-game overlay too (overlay_no_browser_external_links=1; confirmed working)

- Universe label in the title bar, e.g. "Steam [Internal]" (universe_label=, off)

**VGui Library (vgui_library_page=1, with -vgui)**

- Details view: game list, header (name, icon, Play/Install/Purchase button, play time), header art with fade and colour styles, LINKS / CATEGORIES column

- Sections: Welcome, Rental, Friends, Achievements, Workshop, Non-Steam, Screenshots, DLC, News, Cloud

- List view (2020 columns, sorting, kept column settings) and Grid view (store headers, zoom slider, chrome, custom images)

- Filter button (with 2020's Tools filter), search, Back / Forward, filter and view kept across restarts, double click / Enter runs a game

- Library tab menu with the library filters, as 2020 (vgui_library_tab_filters=1)
- Small Mode filter menu: Tools (vgui_smallmode_tools_filter=0) and Downloads (vgui_smallmode_downloads_filter=0) - NOT in the original client
- Large Mode's selection kept across Small Mode (vgui_library_keep_selection=1): 2020's main window kept its games page, and its selection, behind Small Mode. sc_ext notes the selected game as Small Mode opens (the main window's ShowSmallMode) and selects it again once the main window has left Small Mode (its Activate - every way back), if the list no longer has it selected; it waits up to 5 seconds for the row. Details and List views; the Grid view has no list selection. Log: "Small Mode - <appid> was selected in Large Mode ...", "Large Mode again - <appid> selected again (the list had <appid>)" / "... still selected".
- A game's picture on the Downloads page opens that game in the library (Details view, the game selected), as 2020 did: the row's click goes to steam://nav/library/details/\<appid>, 2020's address for it, which 2023's navigator no longer knows (it only opened the library as it was); sc_ext's library takes it as games/details/\<appid>. Log: "vgui-library: library/details/\<appid> -> games/details/\<appid>". An app the current filter leaves out (a tool such as Steamworks Common Redistributables, software, a video, a soundtrack, a hidden game) first switches the library to the first of its filters that shows it - Games, Software, Tools, Videos, Music, Hidden - as picking it from the filter menu would (a search in the box is cleared). Log: "vgui-library: \<appid> is not in the current filter (...) - switched to Tools (0x20)".
- The games list complete on first opening (vgui_library_filter_sync=1, a fix): the games pages filter through the navigator's filter (CAppFilter), which keeps the set of apps that pass it and decides from that set alone. The set is built when a filter is chosen and has to be told about app changes afterwards (licences, app info - change kinds 843h); Small Mode's page does that for its own filter and 2020's games pages did it for the navigator's, but 2023's navigator does not. So a library opened while Steam was still loading its apps (Store first, then Library) kept the set of that moment: the list was short or empty until another filter was chosen. The library page now subscribes to the client's app changes, hands them to the filter on every think, and fills the lists again when a game came into or went out of the set (the Grid view looks at the filter every second anyway). Log: "the navigator's filter follows the client's app changes", then "app changes - N game(s) now pass the filter, M no longer (lists filled again)".

- App icons the client could not fetch are filled in and kept on disk (vgui_app_icon_fallback=1, vgui_app_icon_cache=1)

- Grid picture cache and kept headers (vgui_grid_cache_mb=64, vgui_grid_keep_headers=1)

- Extras, NOT in the original client: vgui_library_software_art, _video_art, _uninstall_button, _stop_button, _news_steam_only, _news_steam_browser, _skin_png, _cloud_all_games, _achievement_progress, _achievements_fill, _friends_fill (all 0), vgui_library_workshop_fill (1)

**VGui Downloads page (vgui_downloads_page=1, with -vgui)**

- Game and Workshop rows in sections with collapse arrows, scroll bar, header values, Network / Disk graph, Pause / Resume, row buttons

- Row art fallback through Windows (vgui_downloads_art_fallback=1); newer games' art from the store art host (confirmed), the whole 231x87 capsule shown (vgui_downloads_full_capsule=1, confirmed), 2x capsules scaled down, the CDN's grey stand-in replaced and apps with no capsule given their Grid view header (untested)

- Library strip above the page (vgui_downloads_library_strip=1)

- The filter button reads "Downloads" on the Downloads page (vgui_downloads_filter_text=1)

**VGui Game Properties (vgui_properties=1, with -vgui)**

- General, Updates, Local Files (incl. Move install folder), Language, Betas, DLC, and the Shortcut tab for non-Steam games; opening on a given tab

- Selected Launch Option on General (vgui_launch_option_remember=1)

**VGui dialogs (with -vgui)**

- Launch options dialog (vgui_launch_options=1), with "Always use this option" (vgui_launch_option_remember=1); Play asks for the launch option again

- "Exiting Steam" shutdown dialog (vgui_exit_dialog=1)

- "Delete Game Files?" uninstall confirmation (vgui_uninstall=1)

- Steam Library Folders dialog (vgui_library_folders=1)

**VGui Settings**

- Voice page and the classic In-Game page (vgui_settings_voice=1, vgui_settings_classic_ingame=1)

- Settings > Library left out (vgui_settings_hide_library=0, not in any client): its settings are the CEF library's

- DPI scaling checkbox on Windows 7 (dpi_scaling_option_win7=1)

**VGui menus (with -vgui)**

- View > Soundtracks opens the VGui Music page (vgui_soundtracks_music_page=1)

- View > Hidden games (vgui_menu_hidden_games=1)

- View > Players (vgui_menu_players=1)

- Help > System Report as a VGui dialog (vgui_menu_system_report=0 - being tested)

**Friends and chat**

- Invisible status in the VGui Friends menus and the overlay (vgui_friends_invisible=1, overlay_friends_invisible=1)

- Friends list web pop-ups (mini profiles, emoticon previews) hidden with the browser on (vgui_friends_hide_web_popups=0)

- Emoticons reach friends on the new chat (chat_emoticons_new_chat=1)

**NOT in the original client, off by default**

- Shortcut icons without the arrow (vgui_shortcut_icon_no_overlay=0)

- End-of-support banner counts below 0 (vgui_eol_countdown_negative=0)

- Snooze as a status you can pick, after Away, in the VGui Friends menus and the overlay (vgui_friends_snooze=0, overlay_friends_snooze=1)

- Taskbar list choices: Snooze, Looking to Play, Looking to Trade, Busy; Console optional; recent games on/off and count (vgui_jumplist_options=0)

- The main window's menus in a global menu bar, for the "Taskbar Menu Bar" Windhawk mod (vgui_global_menu=0, with -vgui). Untested

- Steam Replay (the newer client's "Year in Review" entry) at the end of the \<profile name> menu (vgui_profile_year_in_review=0)

- Personal Calendar in the Store menu, between Wishlist and Points Shop (vgui_store_personal_calendar=0)

- Crashes to Windows Error Reporting (crash_wer=0)

**Diagnostics (sc_ext.log)**

- Version line at startup, crash notes (always on), Join Game log (log_join_game=1), interface log (log_interfaces=1, log_interfaces_in_steam=0)

**Other**

- Your own wording: [locale] in sc_ext.ini (English by default)
- Separate tools: fix_library_art.py (library art), tools\patch_libcef_flags.py (chrome://flags), steamtest\ (interface tests)

## CORE

*adapters, zstd, ugc_bridge, ... - on by default*

- Community images from the current host: achievement icons (and app icons, profile items) of newer games load again (community_assets_cdn=1; new, untested). The 2023 modules ask https://cdn.steamstatic.com/steamcommunity/public/images/..., which no longer has images uploaded in the last years; current clients use https://shared.steamstatic.com/community_assets/images/... for all of them (old ones included). The shorter string is written over the old one in every Steam module as it loads (steamclient - achievement icons, in steam.exe and games -, SteamUI, friendsui, gameoverlayui; sc_ext is loaded into the overlay for this too). Log: "community-cdn: <module> - community images ... now from ...". The China and beta hosts are left alone.

- ZSTD depot-chunk support, so modern/updated games download again. Also inside games and the game servers they start (x86 and x64 steamclient), whose own downloads - a server's Workshop items - go through the same unpacking (x64: Unpack B9A1D0, CUtlBuffer::EnsureCapacity B835A0 / SeekPut B85990, buffer base +8, put +1Ch; x86 as in steam.exe).

- UGC download bridge: translates the retired k_EMsgClientUFSGetUGCDetails request to Cloud.GetFileDetails, so Workshop content downloads again.

- Full "Steam API v23": SteamClient021-023 plus the current versions of Apps, Friends, Utils, UGC, Input, Video, NetworkingSockets, MatchmakingServers, RemotePlay, Timeline, etc., so current-SDK games run. The About dialog reports v023, read live from the interface registry.

- Server-browser friend counts, grown callback structs, MarkDownloadedItemAsUnused, in-process Timeline call results, and the two v23 steamclient exports (Steam_IsKnownInterface / Steam_NotifyMissingInterface).

## -NO-BROWSER

*no_browser, off by default*

This 2023 build no longer parses a -no-browser switch, but it STILL contains the client's own native "browser disabled" page - the classic VGui one with the "See this Support Article" link (localization tokens #Steam_Browser_Disabled / _KB / _KB_URL). sc_ext drives that native page, so web areas show exactly what the original -no-browser showed, with no sc_ext branding at all.

How it works: SteamUI decides to show the disabled page, instead of a web view, exactly when g_pSurface(VGUI_Surface039)->GetBrowserConfig()->IsBrowserEnabled() returns false - the same check the old switch drove. sc_ext (running inside steam.exe) waits for the surface to come up, then edits that one vtable slot in memory so IsBrowserEnabled returns false. Nothing is patched on disk; the edit lives only while sc_ext is loaded and the option is on, so it is fully reversible.

Turn it on in any of these ways:

- sc_ext.ini:            no_browser=1

- Steam launch options:  add  -no-browser   (or -nobrowser / --no-browser)

- sc_ext.ini force_args: add  -no-browser    to the forced switches

Pair it with -vgui (the classic shell is where this native page lives).

Stopping the webhelper (being tested): the page used to last only until the running steamwebhelper drew the real page over it. The 2023 client cannot START without its webhelper - StartupSteam creates CSteamUISharedJSController's "offscreen shared JS context", the hidden web page all of SteamUI's script (sign-in included) runs in, and waits for the browser (keeping the helper from starting at all was tried in builds 2026.12.11.16 - 2026.12.12.2: Steam never opened). What does work on this client is what a launcher script does: let the webhelper start as usual, then rename its exe and the two error reporters and kill the helper - Steam carries on, and a restart finds no file. With -no-browser sc_ext does the same, from memory:

1. the webhelper starts as usual, so startup and the sign-in are untouched;

2. no_browser_webhelper_delay seconds (default 5) after the helper process appears, the files "go missing": the helper-path routine in chromehtml.dll (54B0) and steamclient.dll (361220) now names a file that is not there, and steam.exe's process starts refuse steamerrorreporter(64).exe with "file not found";

3. then the steamwebhelper.exe processes this steam.exe started, and their child helpers, are ended (as taskkill /f does). When the client tries to restart the helper it gets the missing file and gives up, as with the files renamed.

Nothing on disk is renamed or deleted. Other Steam instances' helpers are left alone, and so is the in-game overlay's browser. A longer delay gives the sign-in more time with the browser; 0 stops it as soon as it appears. Tab highlight: the main window's Store / Community / profile tabs are highlighted by the navigator from the web view's "OnURLChanged" signal, which only comes when the webhelper reports the page's address - so with the browser disabled no tab lit up. When the HTML control opens an address while the browser is disabled (it already fakes the "OnFinishRequest" signal then), sc_ext also sends the OnURLChanged the address would have caused (url, isredirect 0, ispageload 1), through the control's own PostActionSignal - the navigator then highlights the tab as usual. Skins: with no page picture the web panel (CWebPanel - itself the HTML control) paints only its own background and the message. The client's own look gives it a solid background; a skin that makes it transparent (Plexed: WebPanelStyle bgcolor "none", fill "none") leaves the page area under it unpainted, so the previous page's picture stays there until the window is resized (then it turns black). That is for the skin to fix with a fully opaque colour - e.g. in Plexed's resource\layout\uinavigatorpanel.layout (whose own colours section redefines ClientBG as "39 27 49 200" - see-through, so the old picture would still show through it): add WebPanelBG="41 27 49 255" to that colours section, then in WebPanelStyle:

```
bgcolor="WebPanelBG"
render_bg { 0="fill( x0, y0, x1, y1, WebPanelBG )" }
```

(the web pages themselves still cover it when the browser is on). A skin that places the web panel left of the window edge (Plexed: WebPanel margin-left=-7; the client's own layout has 0) cuts the first letter of the message off - also the skin's layout.

Games' in-game browsers (no_browser_game_browser_default, _override_null / _init / _webhelper): some games open a browser inside the game through ISteamHTMLSurface (news, store or sign-in pages). It is served by steamclient's own copy of the webhelper start (CSteamHTMLSurface's m_ChromeIPClient - the steamclient 361220 routine above), which connects to Steam's webhelper; with that stopped, ISteamHTMLSurface::Init() fails, and a game that does not cope with that hangs or crashes (as with -no-browser on older clients, which had the same gap). So with -no-browser, each game's in-game browser gets one of three actions:

```
null      - it gets no ISteamHTMLSurface at all, as when Steam has none to give.
            Games written for that skip their browser. Company of Heroes 2 is one:
            all 19 of its uses check for a missing interface, and its
            HtmlSurfaceManager counts one as success - while an Init() that returns
            false is a fatal start-up failure for it ("GAME -- HtmlSurfaceManager
            initialization returned failure").
init      - it gets the interface, with Init() returning false (what the SDK lets
            it return when no browser is available) and CreateBrowser() returning
            no call (k_uAPICallInvalid) at once. That is what a game sees with no
            webhelper anyway (as with Steam's own -no-browser), only without the
            wait for a connection - so it is the default.
```

webhelper - it is not changed: when it asks for a browser, steamclient starts a webhelper for it (only Steam's own webhelper stays stopped). no_browser_game_browser_default (init) is the action for every game, unless its AppID is in no_browser_game_browser_override_null, _override_init or _override_webhelper (comma separated AppIDs; if one is in more than one list, null wins over init, init over webhelper). The shipped sc_ext.ini already lists the games found so far: 231430 Company of Heroes 2 in _override_null (it only runs with null) and 246620 Plague Inc: Evolved in _override_init (it only runs with init). Plague Inc never uses the in-game browser itself; it is a Unity game whose Steamworks.NET wrapper (com.rlabrecque.steamworks.net.dll) fetches every Steam interface in CSteamAPIContext.Init() and returns false if any is missing - GetISteamHTMLSurface included - so with null SteamAPI.Init() fails ("[Steamworks.NET] Failed to initialize CSteamAPIContext") and the game is left without Steam ("LOAD: Unable to load as steam handler is null"). With init the interface exists and its Init() is never called. Other games built on Steamworks.NET (common in Unity games) need init the same way - one more reason init is the default; Plague Inc stays listed in _override_init so it keeps working if the default is changed. How it works: steam.exe tells the games that its webhelper is stopped (a named mutex, Local\sc_ext_no_browser_games); in a game, sc_ext reads the game's AppID (SteamAppId, set by Steam) and the settings, and changes what the game gets when it asks for ISteamHTMLSurface. A game that loads Steam's original steamclient (SteamStub games - no sc_ext in them) is never changed and gets its browser when it asks.

Default web browser instead (no_browser_external_links, off by default; not in any client): with -no-browser, a page that would open in Steam's browser - the main window's Store / Community / profile pages, web pop-ups, links routed into Steam - opens in the system's default web browser, the way steam://openurl_external/ does (vgui::system()->ShellExecute("open_external", url)). The main window then stays on the page it was on: when the address was for its web page (the navigator's web control, +24Ch), the page shown before is shown again a moment later, once the client has finished the switch (the navigator's page switches - GetPage - are noted for that). A web pop-up window still opens, with the "browser disabled" page. Every web view in SteamUI is a vgui::HTML panel and loads its address through one function (82ACB0, which sc_ext already hooks for the tab highlight), so this covers them all. Web views also load pages by themselves (at startup, background panels), so only a load that follows your own click or key press in Steam goes out: a Steam window in the foreground, input in the last 1.5 s, one address per click, not the same address twice within 5 s. POST requests (form data) and Steam's internal pages stay in Steam. Log: "no-browser: <address> - opened in the default web browser" (the address without its query part), and "no-browser: the main window stays on its page (...)".

In the in-game overlay too (overlay_no_browser_external_links, on whenever no_browser_external_links is on; confirmed working): with -no-browser sc_ext turns the browser off in steam.exe only and stops the webhelper, so the overlay (GameOverlayUI.exe - gameoverlayui.dll, with its own statically linked copy of the VGui web code) still opens web windows that stay empty. With the option on, steam.exe loads sc_ext into the overlay, and there:
- a game's web page (ActivateGameOverlayToWebPage; gameoverlayui 87500, address + modal flag) opens in the default web browser and the call is skipped, so the overlay is not brought up for it;
- links opened inside the overlay - a link in a Friends chat, community / profile links, steam://openurl/ and steam://url/ addresses (CBasePanel::ShellExecuteHook 8B8D0, which hands them to the web window factory 83450 at 8C42B / 8C63C / 8C6F6) - open in the default web browser, and the factory returns no window (those three call sites already allow for that), so no empty overlay window is left.

The rules are the main window's: http/https only, steamloopback.host stays, input in the last 1.5 s, one address per input, not the same address twice within 5 s; there is no foreground check (the game's window is in front while the overlay is up). The page is opened with ShellExecute ("open") on a separate thread, so the game is not held up; a game in exclusive fullscreen may minimise when the browser comes to the front. The overlay knows -no-browser is on from the mutex steam.exe already publishes for games' in-game browsers, from no_browser=1 in sc_ext.ini, or from its own "browser disabled" state. Not changed: the overlay's store pages (ActivateGameOverlayToStore - the overlay is brought up before the page opens, so it would be left open with nothing new), in-game purchase confirmations (MicroTxn - the game waits for the overlay's answer), and the overlay's Web Browser button. Log (the overlay's log lines): "overlay-links: <address> - a game's web page / a link in the overlay, opened in the default web browser", "overlay-links: the browser is off (...)"; "overlay-links: gameoverlayui.dll differs ..." if the build is not the July 2023 one.

Log lines (sc_ext.log) show how far arming got:

```
"no-browser: ON ..."                              option is on
"no-browser: surface ready; armed ..."            vtable hook in place
"no-browser: IsBrowserEnabled forced false ..."   fired on first web view
"no-browser: Store / Community / profile tabs highlight ..."   tab fix armed
"no-browser: <url> - OnURLChanged sent for it (tab highlight)"
"no-browser: the webhelper starts as usual and is stopped once Steam is up"
"no-browser: the webhelper is running - stopping it in N s"
"no-browser: webhelper stopped (N process(es) ended) ..."
"no-browser: the webhelper's path was asked for again ..."   a restart refused
"no-browser: ...steamerrorreporter.exe not started ..."      a reporter refused
"no-browser: games' in-game browsers ... - default init; overrides ..."  (steam.exe)
"no-browser: app N - in-game browser ...: null|init|webhelper (default|override)"
                                                 (in the game's part of the log)
"no-browser: ISteamHTMLSurface::Init - false ..."           (game, action init)
"no-browser: a game's in-game browser (ISteamHTMLSurface) - steamclient starts..."
```

A "gate mismatch" / "not sane" / "never appeared" line instead means the page was not armed (e.g. a different SteamUI build) and nothing was changed.

## -OLDBIGPICTURE

*old_bigpicture, on by default*

Restores the old "tenfoot" Big Picture UI. The full tenfoot UI is still present in this build (CTenfootController, CSteamRootDialog, the /tenfoot/ assets); what disables it is CStartupModeManager's "should use gamepadui" predicate, which July 2023 hardwired to always return true - so every path that would pick the old UI is overridden to the CEF "gamepadui" one ("forcing gamepadui, overriding tenfoot/bigpicture"). This is the same gate the May-2023 -oldbigpicture flag drove; sc_ext forces it back to false, so Big Picture opens the old UI again.

With it on, entering Big Picture (e.g. Alt+Enter, or the menu) opens the old tenfoot UI instead of the CEF one. The classic -vgui main window is unaffected (its own mode check runs earlier and is left alone). Nothing is patched on disk

- the predicate is hooked in memory only while the option is on.

Turn it on:

- sc_ext.ini:            old_bigpicture=1

- Steam launch options:  add  -oldbigpicture

- sc_ext.ini force_args: add  -oldbigpicture

Log lines (sc_ext.log): "old-bigpicture: requested ..." then "old-bigpicture: ON - Big Picture / Alt+Enter will open the old tenfoot UI". A "predicate prolog mismatch" line instead means a different SteamUI build and nothing was changed.

## UNIVERSE_LABEL

*universe_label, off by default*

Shows a chosen universe name in brackets in the root window title ("Steam [Internal]", "Steam [Beta]", ...), the way internal (non-public-universe) Valve builds label themselves. Normally the title appends the LIVE universe name only on internal builds (public builds show a plain "Steam"), so a public client never shows one. sc_ext forces the internal-title path and substitutes the universe enum that feeds the suffix formatter, so the bar reads whatever you pick.

Two title sites are each patched in two places (in memory only, while the option is on): the "universe == public" chooser branch is forced to the internal path (NOP at RVA 0xB05EE / JMP at 0x248848), and the "call edx; push eax" that pushes the live universe enum (RVA 0xB0612 and 0x248889) becomes "push \<enum>; nop". Cosmetic only.

Set it in sc_ext.ini:

```
universe_label=internal     ("Steam [Internal]")
universe_label=beta         ("Steam [Beta]")
universe_label=dev          ("Steam [Dev]")
universe_label=public       ("Steam [Public]")
universe_label=             (empty / off: title untouched)
```

(1-4 also work, mapping to Public/Beta/Internal/Dev.) -internaltitle on Steam's command line / force_args is a shortcut for universe_label=internal.

Log lines (sc_ext.log): "universe-label: requested ..." then "universe-label: ON - title bar forced to [\<name>]". A "byte mismatch" / "incomplete patch" line instead means a different SteamUI build and nothing (or only part) was changed.

## WORKSHOP: ITEMS REMOVED ON THE SERVER KEPT

*workshop_keep_removed_items, 0 by default (off; NOT in any client)*

The client's Workshop sync (steamclient.dll, run per game) drops an installed Workshop item - and its folder under steamapps\workshop\content\\<appid> is then deleted - in two cases that a server-side removal sets off (each is written to logs\workshop_log.txt):

1. the item is no longer in your subscription list from the server ("Detected workshop change : removing unsubscribed item \<id>"). An item deleted or banned on the server leaves your subscriptions - but so does an item you unsubscribe from on the Workshop web page; the client cannot tell the two apart.
2. its details come back as FileNotFound (9), AccessDenied (15) or NoMatch (42): deleted, banned or made private ("removing unknown item \<id>").

```
0  off - as Steam does
1  keep the items Steam reports as gone: case 2 always, and case 1 when the item's last
   details already said gone. An item can still be deleted through case 1 if it leaves your
   subscriptions before Steam has reported it gone.
2  also keep any item that leaves your subscriptions (case 1), unless it was unsubscribed
   through the client or a game (UnsubscribeItem) - that still deletes it as usual. Items
   unsubscribed on the Workshop web page are kept too; delete their folders yourself.
```

A kept item stays as it was - installed, listed in steamapps\workshop\appworkshop_\<appid>.acf - and is not downloaded again (there is nothing left on the server to download). Games that only load the items you are subscribed to may no longer load it, but its files stay. Log: "workshop-keep: ON (mode n)", then once per item "workshop-keep: [AppID n] item \<id> - gone on the server (result 9), kept (files stay)" / "- left your subscriptions (not through the client), kept", or "- unsubscribed through the client, removed as usual".

## PRIVATE BETAS

*private_betas, on by default*

Steam no longer includes private (access-code) branches in the game info it sends - only a "privatebranches" marker - so the 2023 client accepted codes but never showed the branch. Current clients fetch it with a newer message after the code check (ClientPICSPrivateBetaRequest/Response, EMsg 8907/8908). sc_ext sends that request from the 2023 client's own code-check job, keeps the returned branch data in sc_ext_privatebetas.bin, and merges it into the game's info whenever the client reads it, so the branch appears in the Betas dropdown (VGui and CEF), can be opted into, and downloads normally. The data is a snapshot: if the private branch gets a new build, enter the code again. Log lines start with "private-betas:".

## CHAT EMOTICONS FOR THE NEW CHAT

*chat_emoticons_new_chat, on by default*

The -nofriendsui chat turns ":name:" for emoticons you own into "ːnameː" (U+02D0) and sends messages the old way (CMsgClientFriendMsg). The new chat never reads that form, so friends on it got no emoticon - the original client behaved the same. A 1:1 message that carries one is now sent as the new chat sends it: FriendMessages.SendMessage with ":name:" and contains_bbcode, through the client's own IClientUnifiedMessages; the server should turn that into [emoticon]name[/emoticon] (an [emoticon] tag sent directly showed up on the new chat as plain text). The log line shows the start of what was sent and what the server made of it. Once the server has accepted it, the client's old send still runs for everything on your side (chat window, history) with only its network step skipped, so the friend gets it once. The send waits for the server's reply (up to 2 seconds); without an OK the message goes out the old way. Messages without emoticons, and group chats, are unchanged. The server also sends such a message back to your own session, which showed it twice in your chat window until Steam restarted. Each message sent this way is remembered (by friend and text, for a minute, from just before it is sent) and its one copy from the server is dropped - the server tells your session about a message you sent ("ːnameː" form) and the client stores it as yours a second time; the old FriendMsgEchoToSender and the new FriendMessagesClient.IncomingMessage are watched the same way. Log lines start with "chat-emoticons:".

## VGUI LAUNCH OPTIONS

*vgui_launch_options, on by default with -vgui*

When a game with several launch options is started, the 2023 client hands the "ShowLaunchOption" step of the launch to the CEF UI. sc_ext shows the classic dialog instead, rebuilt from the 2023 client's own steam/cached/LaunchOptionsDialog.res: one radio button per launch option (the client's own descriptions, e.g. "Play %game%"), Launch continues the launch with that option, Cancel / closing the window cancels it - the same calls the 2020 dialog made. Play in the VGui library (details header, list, grid) and in the game menu asks for the launch option, so the dialog comes up - see "Play asks first" under ALWAYS USE THIS OPTION. Log lines start with "vgui-launch-options:".

## ALWAYS USE THIS OPTION

*vgui_launch_option_remember, on by default*

Newer clients remember a game's launch option: "Always use this option" in their launch options dialog, and "Selected Launch Option" (Ask when starting game / each option) on the General tab of Properties. The 2023 client has no code for it, so sc_ext adds both to the VGui dialogs:

- the launch options dialog gets an "Always use this option" checkbox under the options (the dialog grows by one row). Launching with it ticked remembers that option; launching with it clear forgets a remembered one, as the newer client does. A game with a remembered option then starts with it straight away, without the dialog.

- Properties > General gets the "Selected Launch Option" dropdown for games with two or more launch options. It takes the place of the layout's Big Picture per-game overlay row (which 2023 leaves empty and hidden), so it sits under Steam Input with the same style. Choosing "Ask when starting game" brings the dialog back.

Where it is kept: exactly where the newer client keeps it - the user's local config (localconfig.vdf), key WebStorage\Apps\\<appid>\DefaultLaunchOption\\<hash>, value the option's number ("-1" = ask). sc_ext writes it through the 2023 client's own config store, the same way the 2023 SteamUI's Storage.SetString does. \<hash> is the newer client's hash of its launch option list, so a changed list forgets the choice. sc_ext builds that list exactly as the newer client's SteamUI does (number, description, game name, type, VR flag, game-theater-exempt flag), so both clients use the same entry and see each other's choice. Play asks first: the 2023 client only reaches its launch option step when Play passes launch option -1 ("ask"), which only its CEF UI did - the VGui library's Play and the game menu's Play passed 0, so the first option started straight away and neither "Ask" nor a remembered option took effect. With vgui_launch_options on, both now pass -1, as 2020's VGui Play and the newer client's Play do: one launch option still starts at once; with several, the remembered one starts, or the dialog asks. (The game menu's Play is a one-byte change in its RunGame message, only after its bytes check out - log line "vgui-launch-options: the game menu's Play asks ...".) Texts: the newer client's own strings in the client's language (taken from its steamui files, 31 languages), or [locale] launch_option_remember / launch_option_ask / launch_option_label. Log lines start with "launch-option:".

## VGUI EXIT DIALOG

*vgui_exit_dialog, on by default with -vgui*

The 2023 client still has the classic "Exiting Steam" dialog (CSteamShutdownDialog, steam/cached/steamshutdowndialog.res) and its shutdown controller still creates it, but it then also tells every CEF page that registered for User.RegisterForShutdownStart / State / Done / Failed, and the CEF shutdown dialog covers the VGui one. sc_ext makes those four registrations drop the callback, so only the VGui dialog (with its "waiting for game / download / cloud / logoff" lines) is shown; the desktop-browser UI mode also gets the VGui handler. Log: "vgui-exit: ON ...".

## VGUI UNINSTALL CONFIRMATION

*vgui_uninstall, on by default with -vgui*

The 2023 client still has its VGui "Delete Game Files?" / "Delete Application Files?" box (CGameActions' native uninstall-confirm handler), but its uninstall manager only uses it when the CEF UI hasn't registered for the confirmation - and it always has. CGameActions::DeleteApp also brings the library window up (out of mini mode) so the CEF dialog has somewhere to appear. sc_ext patches the manager to take its native path and drops that library restore, as in the 2020 client. Covers the library's right-click "Uninstall..." and everything else that goes through the manager.

Off: vgui_uninstall=0.  Log: "vgui-uninstall: ON ..." at startup.

## VGUI FRIENDS: INVISIBLE STATUS

*vgui_friends_invisible, on by default*

The VGui Friends list (-nofriendsui) lives in friendsui.dll. Its status menu builder already contains an "Invisible" item (status 7, "#Friends_invisible"), but adds it only when the new friends UI is active - and in that layout it drops Away, Busy, Looking to Play/Trade and Offline. sc_ext patches friendsui.dll as it loads so the classic menu shows Invisible right above Offline, with the usual check mark when you are invisible. The status handler and the status name table already handle Invisible, so nothing else changes. Only the July 2023 friendsui.dll is patched (checked byte for byte). The main window's Friends menu (regular and mini mode) gets the same: steam.menu already defines Invisible between Busy and Offline, and the menu updater already checks it when you are invisible, but in the classic layout it hides the item. sc_ext hooks that menu updater and shows the item again after each update; the first time, it logs the Friends menu's items ("vgui-friends-invisible: main window menu bar ..."). The in-game overlay's Friends window is the same friendsui.dll, running inside GameOverlayUI.exe, which sc_ext is not otherwise part of (the overlay loads the plain steamclient.dll). steam.exe starts the overlay suspended, loads sc_ext.dll into it, then lets it run; in the overlay sc_ext does nothing but this friendsui patch. Log (steam.exe): "overlay: sc_ext loaded into the overlay process"; then lines from GameOverlayUI.exe. Overlay only off: overlay_friends_invisible=0.

Off: vgui_friends_invisible=0 (all of these menus).  Log: "vgui-friends-invisible: ON ..." once for the main window menu and once when the Friends UI module loads.

## VGUI FRIENDS: SNOOZE STATUS

*vgui_friends_snooze, off by default; NOT in the original client*

Snooze (persona state 4) is the status the client sets by itself after a few hours idle; no client let you pick it. With vgui_friends_snooze=1 it is offered right after Away:

- VGui Friends list (-nofriendsui), status menu: friendsui.dll already names state 4 "#Friends_snooze", and its status command goes straight to IClientFriends::SetPersonaState, so sc_ext adds one more item to the menu, built the same way as Away (status 4). Away used to carry the check mark for Snooze as well; now Snooze has it.
- Main window Friends menu (regular and mini): steam.menu is not changed on disk. As the menu file is read, sc_ext adds a Snooze entry (text "#Friends_snooze", steam://friends/status/snooze) after Friends > Away, unless the file already has one. After each menu update Snooze gets the check mark when you are snoozing, instead of Away. Choosing it calls SetPersonaState(4) on SteamUI's own friends interface.
- steam://friends/status/snooze also works where the other steam://friends/status/ commands do (friendsui's handler).
- In-game overlay: the overlay's Friends window gets the same item (overlay_friends_snooze=1; it loads sc_ext into GameOverlayUI.exe, as overlay_friends_invisible does).

Only the July 2023 friendsui.dll and SteamUI.dll are patched (checked byte for byte). Whether Steam keeps a Snooze you picked yourself, or switches you back to Online when you are active again, is up to the client and Steam's servers.

Log: "vgui-friends-snooze: ON ..." once for the main window menu and once when the Friends UI module loads; "vgui-friends-snooze: main window menu file - Snooze added after Friends > Away"; "vgui-friends-snooze: ... SetPersonaState(4)" when you pick it.

## TASKBAR LIST: MORE CHOICES

*vgui_jumplist_options, off by default; NOT in the original client (Busy was there in older ones). Its first name, vgui_jumplist_statuses, still works.*

What the Steam taskbar button's list (jump list) shows is set in Settings > Interface > Set Taskbar Preferences. With vgui_jumplist_options=1 that dialog offers more:

- **Statuses:** Snooze, Looking to Play, Looking to Trade and Busy, in the Friends menu's order (Online, Away, Snooze, Play, Trade, Busy, Invisible, Offline), with the check mark on your current status as for the others. The items open steam://friends/status/snooze, /play, /trade and /busy; the 2023 friends module (-nofriendsui) handles busy itself, sc_ext adds snooze, play and trade (SetPersonaState 4, 6, 5). This also makes the main window's Friends > Looking to Play / Looking to Trade work, which 2023 no longer handled.
- **Console:** the client adds Console whenever the console is enabled, with no setting; now it has a box, between SteamVR and Exit Steam.
- **Recent games:** a box to show or leave out the "Recent" games, and how many (1-31; the client's own count is 5, from @OSJumpListMRUSize).
- **The limits are Windows', not Steam's.** The client adds every item you tick. Windows shows only so many tasks (16 is the figure known from Windows 7; fewer if the screen is not tall enough), and only as many recent games as its "recent items" setting allows (JumpListItems_Maximum; 10-13 by default depending on the Windows version). The dialog says so in a note above its lower divider; its wording is jumplist_limit_note in [locale].

How: the dialog's layout file is not changed on disk - as the client applies it, sc_ext adds the missing check boxes, the Console box (also to the "place" layout's list), the recent games row and the note, and moves the rest down. The destinations are stacked by the file's own layout { place ... } block, which vgui2_s.dll reads from its own copy of the file; there the block's y moves down with the status rows and ShowConsole goes into its list before ShowExit. Skins with the older layout (ShowBusyStatus) work too. The choices are saved with the client's own taskbar settings ("JumplistSettings"), in bits the client does not use (0x100000 Snooze, 0x200000 Play, 0x400000 Trade, 0x800000 Busy, 0x1000000 Console off, 0x2000000 recent games off, 0x7C000000 the count). Only the July 2023 SteamUI.dll is patched (checked byte for byte).

Log: "vgui-jumplist: ON ..." and one line each for Console and recent games at startup; "vgui-jumplist: Set Taskbar Preferences - ..." the first time the dialog opens; "vgui-friends: steam://friends/status/... - SetPersonaState(n)" when a new status item is used.

## TASKBAR LIST: GAME ICONS

*jumplist_game_icons, on by default (a fix)*

The client points each recent game in the taskbar list at steam\games\<clienticon>.ico. It only downloads that file when it makes a desktop shortcut, so many games had no icon in the list (the library uses other pictures). sc_ext downloads a missing one (images/apps/<appid>/<clienticon>.ico, asked for on the same hosts as the app icon fallback, newer ones first). A game without one - or whose .ico no host has - gets its library icon (common/icon, a .jpg; the app icon fallback's copy in appcache\sc_ext_icons when there is one) converted to steam\games\sc_ext_<appid>.ico. When a download is done the list is rebuilt, so the icon appears within a moment; each game is tried once per session. Log: "jumplist-icons: app <id> - icon fetched (...)" or "- no icon found (...)".

## PROFILE MENU: STEAM REPLAY

*vgui_profile_year_in_review, off by default (NOT in any VGui client)*

The newer client's profile menu (its supernav "Profile Supernav", #Menu_Profile_Root) ends with #Menu_YearInReview after Inventory, with the URL list's entry YearInReview, and shows it when it shows Groups...Inventory. With vgui_profile_year_in_review=1 the 2023 main window's \<profile name> menu gets the same item, last, after Inventory, and only when the client shows Groups...Inventory (the same test). The text is the newer client's own, in the client's language (English "Steam Replay", Polish "Podsumowanie roku na Steam", ...); [locale] profile_year_in_review replaces it. The 2023 public/url_list.txt has no YearInReview, so the newer client's entry - url "%store%/yearinreview", method "internal", filter "store" - is added to the list as the client reads the file (in memory; the file is not changed, and an entry the file has of its own is left as it is). The item opens it in the main window like the menu's other pages (web/url/YearInReview). Log: "year-in-review: YearInReview (%store%/yearinreview) added to the URL list", "year-in-review: ON - Steam Replay in the profile menu".

## STORE MENU: PERSONAL CALENDAR

*vgui_store_personal_calendar, off by default (NOT in any VGui client)*

The newer client's Store menu (its "Store Supernav") has #Menu_PersonalCalendar between Wishlist and Points Shop, always shown, with the URL list's entry StorePersonalCalendar. With vgui_store_personal_calendar=1 the 2023 main window's Store menu gets the same item in the same place. The text is the newer client's own, in the client's language (English "Personal Calendar", Polish "Osobisty kalendarz", ...); [locale] store_personal_calendar replaces it. As with Steam Replay, the 2023 public/url_list.txt has no StorePersonalCalendar, so the newer client's entry - url "%store%/personalcalendar/", method "internal", filter "store" - is added to the list in memory as the client reads the file (an entry the file has of its own is left as it is). The item opens it in the main window (web/url/StorePersonalCalendar). Log: "personal-calendar: StorePersonalCalendar (%store%/personalcalendar/) added to the URL list", "personal-calendar: ON - Personal Calendar in the Store menu".

## VGUI FRIENDS: NO WEB POP-UPS

*vgui_friends_hide_web_popups, off by default; NOT in the original client*

The 2023 VGui Friends list (-nofriendsui) shows two web pages as hover pop-ups: a friend's mini profile, and an emoticon's preview in the emoticon list. VGui clients before that had no pop-up there. Both are ordinary tooltips whose text is a community address; the tooltip window shows such a text (http:// or https://) in a small web view, hides its text label and waits for the page to load and size itself before it appears. With Steam's -no-browser the page never loads, so the window never appears - that is why the pop-ups are gone there. With vgui_friends_hide_web_popups=1 the window takes that same path without opening the page: nothing pops up, and the browser stays on for everything else (store, community, chat, overlay pages). Tooltips with plain text are not affected. It also applies to the Friends window in the in-game overlay when sc_ext is loaded there (overlay_friends_invisible). Log: "vgui-friends: web pop-ups (mini profiles, emoticon previews) hidden - the browser stays on", and "vgui-friends: web pop-up not shown (...)" the first time one is held back.

## DPI SCALING OPTION ON WINDOWS 7

*dpi_scaling_option_win7, on by default*

Settings > Interface has a "DPI scaling" checkbox (SettingsSubInterface.res defines it for every Windows). The settings page hid and disabled it in code unless the OS is Windows 10 or newer and user32.dll has SetThreadDpiAwarenessContext; both checks are skipped, so it shows on Windows 7 too. The setting (HKCU\Software\Valve\Steam DPIScaling) is saved as usual, but the client applies it through SetThreadDpiAwarenessContext, which stock Windows 7 does not have: there it changes nothing. Off: dpi_scaling_option_win7=0. Log: "dpi-scaling-option: ..." line.

## SETTINGS: VOICE PAGE AND CLASSIC IN-GAME PAGE

*vgui_settings_voice, vgui_settings_classic_ingame, both on by default*

The 2023 client still ships steam/cached/SettingsSubVoice.res and SettingsSubOverlay.res but no code that builds them. sc_ext adds both to the VGui Settings dialog, laid out by those .res files as they are, with 2023 code behind each control:

```
Voice        after Cloud. Microphone device name, Change device (Windows recording
             devices), microphone and speaker volume, microphone boost (only enabled
             when the hardware has it), Test microphone (toggles the client's voice
             calibration; the level meter follows the input peak), Repair audio (the
             client's mic re-init), voice transmit mode (auto / push-to-talk /
             push-to-mute) and the push-to-talk key (enabled for push-to-talk and
             push-to-mute). The 2023 localization has no text for this page, so its
             labels and its list entry show their tokens ("#Steam_..."). The list entry
             token, #Steam_Settings_VoiceTitle, is a guess named like the other tabs.
In-Game      right after the 2023 In-Game page, which stays; both are titled In-Game.
(classic)    Enable overlay, overlay and screenshot hotkeys, screenshot notification /
             sound / uncompressed copy, Set screenshot folder (the 2023 folder dialog
             and checks) and the overlay home page. Same settings as the 2023 page: OK
             writes only what was changed on this page, after the 2023 page has saved.
```

Both pages save on OK, like the rest of the dialog. Off: vgui_settings_voice=0 / vgui_settings_classic_ingame=0. Log: "vgui-settings: ..." lines.

Library page (vgui_settings_hide_library, off by default; not in any client): the 2023 dialog's "Library" page (#Steam_Library) holds the CEF library's settings - display size, low bandwidth and low performance modes, community content, game icons in the left column - which the VGui library does not use. With vgui_settings_hide_library=1 the dialog's add-page helper skips it, so it is not in the list (or the sheet); the page itself still exists, hidden, and the dialog keeps and saves its values as before. Log: "vgui-settings: the Library page (CEF library settings) left out".

## VIEW > SOUNDTRACKS

*vgui_soundtracks_music_page, on by default with -vgui*

2023's View menu item asks for steam://open/library/view/soundtracks, which ends in the web library. With this on, that item opens the VGui Music page instead (the navigator's own "music" page, CMusicPage_Details - albums, artists, playlists, the page 2020 reached from the Library's Music choice). Only the menu item is redirected; the URL from anywhere else is left to the client. From Small Mode it switches to Large Mode on the Music page, as 2020's View > Music did (the root dialog's Music page switch only brings the Small Mode window back while Small Mode is on, so it used to do nothing; 2020's menu route called the main window's Activate first, which leaves Small Mode - sc_ext does the same). Log: "vgui-soundtracks: ..." lines; "vgui-menu: from Small Mode - Large Mode first (as 2020)".

## VIEW > HIDDEN GAMES

*vgui_menu_hidden_games, on by default with -vgui*

The menu item asks for steam://open/library/collection/hidden (the web library's hidden collection), which in VGui mode only brought up the plain library. 2020's View > Hidden games showed the library with the navigator's Hidden filter - the GAMES menu's "Hidden (n)" entry, which 2023's navigator still builds. With this on, the item opens the library and hands the navigator that same filter (SetFilterPanel: page 2, filter_flags 4000h). From Small Mode it switches to Large Mode on the library with the Hidden filter, as 2020's did (before, the filter was set behind the Small Mode window and only showed after switching to Large Mode by hand). The Small Mode window's own filter menu has no Tools or Downloads entries in 2020 or 2023 (the filter-menu builder leaves those two out when the menu is Small Mode's); vgui_smallmode_tools_filter / vgui_smallmode_downloads_filter add them (see the library page section). A game is hidden the 2020 way: right click > Set categories... > "Hide this game in my library"; a hidden game's menu has "Remove from hidden". Log: "vgui-menu: View > Hidden games - the library with the Hidden filter".

## VIEW > PLAYERS

*vgui_menu_players, on by default with -vgui*

The menu item asks for steam://friends/players, which goes to the new Friends UI - kept from opening by -nofriendsui, so nothing happened. The VGui Friends UI still answers steam://friends/oldplayers with 2020's Players dialog (Current players / Recent players tabs); with this on, the menu item asks for that. Log: "vgui-menu: View > Players - the VGui Players dialog".

## HELP > SYSTEM REPORT

*vgui_menu_system_report, OFF by default - being tested*

The menu item asks for steam://open/systemreport, which only the new (web) UI answers, so nothing opened in VGui mode. The report itself is still made by SteamUI's system report controller: it writes systemreport-\<date>\<time>.txt into its folder and can upload it to Valve. With this on, the menu item opens a VGui dialog laid out like the new client's System Report window: the title, "Steam has collected the following Steam logs and data for your system:", the report in a scrolling box, and Submit / Copy / Close.

- The 2023 controller picks its report folder with GetTempFileNameW (%TEMP%\XXXX.tmp, a new name every Steam start) - but Windows creates that name as an empty FILE, and the controller only checks that the path exists, so the report file could never be created in it ("failed to open system report file" in logs\steamui_system.txt). Before a report is made, sc_ext replaces that empty file with a folder of the same name (only if the file is empty). Log: "... - the controller's folder "..." was an empty temp file - now a folder". (If the controller was never set up at all, sc_ext runs its own Init first.)

- The content on Windows: the 2023 controller only fills the file on SteamOS 3 (the output of steamos-systemreport) and leaves it empty everywhere else. The newer client fills it with a "systemreport" KeyValues document made by its own SteamUI. The 2023 client makes the same kind of document for Steam Support (what the help site asks for through User.RequestSupportSystemReport): IClientUtils::GenerateSupportSystemReport, then GetSupportSystemReport. sc_ext asks for that while "please wait" shows and writes its text into the controller's report file, so the box shows it, Copy copies it and Submit uploads it. The zip of system logs that comes with it is not used. Log: "... asking for the client's support report", "... the client's support report: N bytes of text written to the report file".

- If that report cannot be had, the empty report is shown as made (an empty box, no error) and Submit does nothing - there is no point in uploading an empty report.

- If making the report fails, the client's own reason is copied from logs\steamui_system.txt into sc_ext.log ("... - client log: ...").

- Opening the dialog makes a new report (the same controller call the new UI makes); "Collecting system information..." shows until it is done. Submit and Copy wait for it.

- Copy puts the whole report on the clipboard (as the file has it). Submit uploads that report through the controller, as the new client's button does; the line at the bottom left says when it is done or if it failed. Nothing is uploaded unless Submit is pressed.

- In the box, tabs are shown as spaces (8-column stops) - VGui's text box has no tab stops.

- The layout is sc_ext's own, written to steam\cached\sc_ext_systemreport.res (again if it is missing or out of date). Its texts are the newer client's own (title, the line above the box - "please wait" while the report is made, "uploading" while it is submitted - the buttons, and the upload result), in the client's language; [locale] system_report_\* replaces any of them. Only "could not be generated" has no newer-client text.

- The newer client's own collector (computer model, CPU flags, GPU and monitors, RAM, disks, OS details, Windows error reports) lives in its SteamUI, not in steamclient; the 2023 support report covers similar ground but is not identical.

Log: "vgui-menu: Help > System Report - the VGui dialog", "... - generated (1) \<file>", "... - N bytes shown from \<path>", "... - submit \<file> -> \<code>", "... - upload answered \<code>".

## VGUI LIBRARY

*vgui_library_page, on by default with -vgui*

The 2023 client lost the VGui library's own code (CGamesPage_Details and its sections, the List and Grid views - both are rebuilt too, see below), but its main-window slot, the shared game filter, the classic game list control (still used by Small Mode) and every gamespage_\*.layout file remain. The Library tab ("library", "library/..." pages) opens a VGui Details-view page built from resource/layout/steamrootdialog_gamespage_details.layout, with the client's own game list on the left, set up as 2020's details page set it up (icon + name columns, sections, collapse arrows, sorting, typing to jump, its right-click menu). Being restored one piece at a time. Stage 2 adds the details header for the selected game, rebuilt from its layouts (gamespage_details_gametitleheader / _subheader / _subheader_labels):

- the game's name (for a non-Steam shortcut, which has no app info: the name the library shows for it)

- the game's icon at 32x32 (a non-Steam shortcut's own icon is asked for in its large size; the client's general icon routine hands shortcuts the list's 16x16 one)

- the Play / Install / Preload button, worded and styled by 2020's rules (Launch for tools, Watch for videos); clicking it does what the list's right-click Play does. A game in the library you do not (or no longer) own gets 2020's Purchase button (Renew for an expired license, Activate for a guest pass). A non-Steam shortcut is started by its game ID (shortcut type, its ID in the high half) - what the client's RunGame needs for it; the plain app ID started nothing.

- PLAY TIME (the client's playtime cache) and LAST PLAYED, or the purchase / added date when the game hasn't been played in the past year (as 2020 did)

The header strips size themselves as 2020's did (name + spacing; labels + button + margins), reading GameDetailsTitleHeader.HorizontalSpacing and GameDetailsSubHeader. HorizontalSpacing / .VerticalMargin from the layouts' colors sections. While the page is shown the Library tab is highlighted, and the navigator shows the groups 2020's details page asked for (library, filters, views - not the URL bar or zoom). The play time labels sit beside the button: 2020 placed them after a client-list arrow (ClientListButton) that 2023 can no longer create, so a zero-width stand-in by that name takes its spot in gamespage_details_subheader.layout (without the button style, whose arrow image would otherwise be drawn beside the labels). Back / Forward: the navigator keeps no history of its own - it records each of its VGui pages in the web view's history (a blank data: page naming the page) and switches back to that page when Back / Forward lands on it. The VGui Library and Downloads pages skip the navigator's own page switch, so sc_ext records them the same way (with the navigator's own code for that step), and Back / Forward now move between them and web pages in order. The game list keeps its own settings again - shown columns (Icons), collapsed sections, sort - in the main window's user config (SteamRootDialog), as 2020's list did. Search works again: the navigator's search handler and the shared game filter are intact in 2023, but the navigator never stored its search box (still made by uinavigatorpanel.layout); sc_ext stores it when the page is built. The filter button beside the search box ("GAMES" - All games, Recent, Installed, Favorites, Applications, Videos, Hidden, ...) works again: 2023 keeps the navigator's filter menu builder, its SetFilterPanel handler and the apply routine, but only makes a plain MenuButton "library_filters" from the layout and never stores it where the apply routine looks ([nav+27Ch]), so nothing happened. sc_ext stores it and gives it 2020's OnShowMenu (the navigator's builder). Tools: 2020's menu ended "... | Tools (n) | Downloads | Hidden (n)"; 2023 dropped the Tools item (and 2020's separate ToolsPage it opened), leaving two dividers in its place, though the builder still counts tools and the shared filter still has a tools type (filter_flags 20h: apps whose type is Tool). sc_ext puts "Tools (n)" back between those dividers - it shows the games list with the tools type, which is what 2020's ToolsPage listed - lets the navigator keep 20h as its current filter (2023's apply routine only kept the types its menu still offered), and gives the button the word "Tools" (#steam_library_tools, still in the client's language files) for it. Like the other filters it is kept across restarts. Log: "vgui-library: the filter menu has Tools again (filter type 20h)". The Library tab's menu (vgui_library_tab_filters, on by default): 2023's Library tab drops down Home, Collections | Downloads - the web library's pages, which with this page on all open the same VGui library. 2020's dropped down the same list as the filter button (Games, Software, VR, Music, Videos | Recent, Installed, Favorites, ... | Tools | Downloads | Hidden): the navigator's builder makes both, and 2020's Library label was marked to have its menu rebuilt from it each time it opened. 2023 still has that path (the builder's tab branch, the label's rebuild flag, the call when the menu opens), but the builder is handed an empty label slot. sc_ext marks 2023's Library label and hands it to the builder, so the tab's menu lists the filters again and picking one shows the library with it. vgui_library_tab_filters=0 keeps 2023's Home / Collections menu. Log: "vgui-library: the Library tab's menu lists the library filters (as 2020)". Small Mode's filter menu (NOT in the original client, both off by default): Small Mode's filter button uses the same builder, which in 2020 and 2023 alike leaves out Tools and Downloads when the menu is Small Mode's (its navigator's name holds "_mini"). vgui_smallmode_tools_filter=1 adds "Tools (n)" there; picking it lists the tools in Small Mode itself (Small Mode's own filter takes the tools type as it is, and its button reads "Tools"). It needs the Tools filter above. vgui_smallmode_downloads_filter=1 adds "Downloads"; Small Mode has no Downloads page, so picking it switches to Large Mode and shows the Downloads page, as the main window's Downloads item does. Each has a divider before it, as in the main window's menu. Log: "vgui-library: Small Mode filter menu - ...". Picking a filter shows the library page with it, the button shows the filter's name, and the choice is applied again whenever the page is shown. (Recent groups the games by Today / Yesterday / ... as 2023's list does, and, as 2020, sorts them by last played, newest first - 2023's list no longer has that sort, so it is 2020's, rebuilt; other filters sort by name again.) The filter is kept across restarts, as in 2020: the navigator still writes filter_flags and filter_tag (the category, for a user category) into the main window's user config when Steam saves it, but 2023 dropped the part of its ApplyUserConfigSettings that read them back. That part is added after the client's own, so the Library opens with the filter it had when Steam was closed. Log: "vgui-library: game filter restored ...". Double click (or Enter) on a game runs it, as 2020's page did: the list turns a double click into Enter for its parent, and the page runs the selected game (RunGame, like the right-click Play) when exactly one is selected. The title strip shows the game's icon left of its name (the same CSteamApp image the list's icon column uses, drawn at 2020's 32x32 - the list keeps its own row size); as in 2020 it appears once the image has loaded. Small Mode: its page looks into the main window's games-page slot with dynamic_cast, so the Library (and Downloads) page interfaces carry type info of their own - without it, switching to Small Mode crashed. The right column (LINKS, CATEGORIES), as 2020's UpdateDetailsData filled it for the selected game (the controls are still in steamrootdialog_gamespage_details.layout):

- steam:// links, opened by the link itself (2023's own game actions open the same URLs): Achievements (only when the game has any - IClientUserStats), Discussions, Support, Community Groups (search by the game's name), News, Store Page, Community Hub, Steam Guides, Write a review (not for demos), DLC (only when it has DLC).

- Manual: the game's own manual URL from its app info, in the external browser.

- CD key, guide, controller configuration and Set/Change categories call the same CGameActions handlers 2020's link messages reached (ViewCDKey, ViewGuide, OpenTwoFootConfigurator, OpenEditTagsDialog). Their show/hide tests are 2023's game menu's for the same items (CD key flag, guide, connected Steam / PS4 controller).

- Send guest pass: only when the account has a guest pass for the game; opens steam://guestpasses/ as 2020's page did.

- CATEGORIES: one line per category the game is in ("favorite" reads Favorites), style rightcolumntag; the link below reads "Set Categories..." or "Change categories..." and opens the client's VGui Edit Categories dialog.

- Non-Steam shortcuts and games the client only knows by number get no links (2020 the same); nothing shows without exactly one game selected.

Differences from 2020: no parental-lock handling on the links (2020's CParentalURLLabel greyed them under Family View); the "may write reviews" account flag 2020 checked for Write a review has no 2023 counterpart; categories also show for temporary shortcuts (2023's IClientShortcuts has no such query). Header art (headerimagea/b, the 1024x550 picture behind the title), as 2020's page did it whenever another game is selected - the new picture fades in over the old one in 0.6 s:

1. one of your own screenshots of the game (up to 5 random picks from the client's local screenshot list, not much taller or wider than 2:1; skipped when Family View blocks that feature), scaled to 1024 wide, the middle 550 rows, tinted red, green or blue at random; non-Steam shortcuts use their own screenshots too, applications never (2020's screenshot pick returned nothing for them);

2. otherwise the store's generated header: \<StorefrontCDNURL>/gamedetailsheader/ \<appid>/header_t_\<0-5>.jpg (the address 2023's old Big Picture still builds);

3. otherwise, and always for applications (software), steam/cached/ game_details_header_red / green / blue in turn (2020 tested for applications twice - no screenshots, no store header - so software only ever had these).

vgui_library_software_art=1 (off by default; NOT in the original client) gives applications steps 1 and 2 like games. vgui_library_video_art=1 (off by default; NOT in the original client) is for videos and series (the Movies section): the store answers 404 for their generated header, so after steps 1 and 2 they get one of the store page's own screenshots, picked at random from store.steampowered.com/api/appdetails?appids=\<appid>&filters=screenshots (an episode without a store page of its own uses its series' / film's), scaled, cut and tinted like step 1. Applications and tools get the same fallback when vgui_library_software_art=1 and the store has no generated header for them (tools - games some developers file as "tools" - follow 2020's game path otherwise: your screenshots, then the store header, which the store often does not have for them). Only the app ID is sent; nothing about you. 1 and 2 get their alpha (the fade towards the list and the body) from steam\cached\game_details_header_mask.tga in the Steam folder, and the picture's main colour picks the -red / -green / -blue styles of the LINKS / CATEGORIES headings and the header's labels (all still in the 2023 layouts). Pictures are decoded by Windows (GDI+); 2020 used its own JPEG reader. Log: "vgui-library: header art for \<appid> - ..." (what was asked for, what came back, which picture and colour were used). The sections below the header (2020's Welcome, Friends, Achievements, DLC, Cloud, News ...; their layouts are still in 2023, their code is not) are coming back one at a time, stacked in the page layout's "detailsbody" region as 2020 stacked them:

- Welcome (gamespage_details_welcome.layout): the "Game Info" heading ("Application Info", "Tool Info", ... by type), then
  - what to do next: "To launch \<game>, click the Play button above." (or install / pre-load / coming soon / not available on your platform - 2020's order of checks; worded for games, applications, videos, tools and demos by the "$apptype" variants of the strings)
  - when none of your friends plays it: the Community group search and Add a Friend links (not under Family View's friends lock)
  - the forums / Steam Support line (the support-only line when Family View locks the store)

  Shortcuts and games the client only knows by number get only the first line. The links sit in the text (RichText, as 2020). The heading takes the header art's colour (gamedetails-headerlabel-red / -green / -blue). The friends count is IClientFriends::GetCountFriendsWhoPlayGame, which 2020's Friends section asked and passed on. 2020 rebuilt the text on every details update; here it is rebuilt when the selection or one of its inputs changes. The texts go through the panel's own localize helper, which picks the "token$apptype=\<type>" variants from the panel's "$apptype" dialog variable (ILocalize::ConstructString on its own does not, so most strings stayed as raw #tokens in the first try).

- Rental (gamespage_details_rental.layout): "Rental Information" for a rented video - "You have until \<date> to begin watching ..." before you start it, "... You now have until \<date> to complete watching it." after; the date as 2020 (and 2023's own Panorama rental panel) formats it, strftime "%A, %d %B %H:%M:%S" in local time, so day and month names are English. Steam no longer rents videos, so it will rarely if ever appear.

- Friends (gamespage_details_friends.layout + _friends_list.layout): the friends who play the game, two rows of avatars - those in it right now ("N friends are playing X now"), then the rest ("N (more) friends play X"; in-game first, then online, then offline) - each 40x40 avatar framed by graphics/avatarBorderInGame / Online / Offline as 2020 drew it, as many as fit in the row and a "+N" box for the others. Clicking an avatar opens that friend's profile; "View all friends" and "+N" open the Community's "friends who play" page (steam://url/CommunityFriendsThatPlay/\<appid>). Applications get their own wording. Shown when at least one friend plays it; a friend whose avatar the client has not loaded yet is left out until it has (2020 did the same). Right-clicking an avatar opens that friend's menu, as in 2020: the VGui friends list (friendsui.dll's FriendsUIInterfaceV001, the same call 2020 made) builds it for the friend, and it opens at the avatar. Needs the VGui friends list (-nofriendsui). Hovering an avatar shows 2020's tooltip: the friend's name, then "#friends_ingametooltip" with the game (or, if that string is not loaded, the game's name) or the status (Online, Offline, Away, Busy, Snooze, Looking to Trade / Play). 2020 had the name as the tooltip's title; 2023's tooltip has no title line any more, so the name is the first line of its text. A friend in a non-Steam game shows the name only. vgui_library_friends_fill=1 (off by default; NOT in the original client): 2020 made at most 24 avatars a row, whatever its width; with this, each row shows as many as fit in its width (up to 64), the "+N" box still taking the last place when some are left out. Still one row each. Log: "friends - as many avatars as fit in each row".

  With vgui_library_friends_groups=1 (off by default; not in any VGui client; new, untested) the section shows the groups of the community's "friends who play" page (steamcommunity.com/my/friendsthatplay/\<appid>), each its own row of the 2020 kind (label, avatars, "+N"), in this order: playing now, played in the last 2 weeks, played previously, have it in their library, have it on their wishlist. The data is Player.GetFriendsGameplayInfo#1 { appid } - the service the newer client's library uses (response: your_info 1, in_game 2, played_recently 3, played_ever 4, owns 5, in_wishlist 6, each { steamid 1, minutes_played 2 (last 2 weeks), minutes_played_forever 3 }) - sent through the client's own IClientUnifiedMessages when a game is selected and every 2 minutes while it stays selected, and picked up by the page's 2-second refresh; until the answer is there, or if the service fails, the section is the 2020 one. The friends' avatars and online / in-game state come from the client as in the 2020 rows (in game first, then online, then offline). "Playing now" follows the client rather than the service (whose in_game list is often empty or behind): a friend the client sees in the game moves there from whichever group the service put them in, one the service lists there who has left goes to "played recently", and a friend in the game the service did not list (the client's friends-who-play list) is added there without playtime. The avatar tooltips get a third line: "\<2 weeks> hrs / \<total> hrs" (playing now, played recently) or "\<total> hrs" (played previously); nothing for "own it" and "wishlist". The rows are stacked by sc_ext after the section's own layout (which only places listplayingnow and listplayever), from where the first one went, each as tall as those. Row texts: the newer client's (AppDetails_FriendsPlayedRecently, _FriendsPlayed, _FriendsWishlisted and their _Plural, Playtime_Hours) in the client's language; "playing now" keeps the 2023 client's own text; "own it" has no text in any client - English, [locale] friends_owns / friends_owns_plural. Log: "vgui-library: friends groups for N - a playing now, b played recently, ...", "friends groups shown for N - avatars ...".

- Achievements (gamespage_details_achievements.layout + _achievements_most_recent.layout + _achievements_locked.layout): "ACHIEVEMENTS" for a game that has any (IClientUserStats GetNumAchievements, as 2020; hidden while parental controls block feature 3, as 2020's parental panel was). Under it, as 2020:
  - once one is unlocked, the most recent one (GetLastAchievementUnlocked): its icon in the achievementbg_recent frame, its name, "\<n> of \<m> (\<p>%) unlocked so far" (dialog variables achieved_achievements, available_achievements, achieved_percent) and a progress bar filled achieved / available; hovering the icon shows its name and description;
  - "You've unlocked everything" when nothing is left;
  - while some are left, up to 18 locked ones in order of how many players have them (GetMostAchievedAchievementInfo / GetNextMostAchievedAchievementInfo), achieved and hidden ones left out, each icon in the achievementbg frame, as many as fit in the row with a "+N" box in the last place for the rest; hovering shows the name and description;
  - "View all achievements" and the "+N" box open your achievements page for the game (steam://url/SteamIDAchievementsPage/\<appid>).

  2020 asked for the game's stats when it was selected (RequestCurrentStats) and for the global unlock percentages once they came in, and redrew on the stats callbacks; here both are asked for once per selection and the section follows the page's 2-second refresh, so icons and the locked row can fill in a moment after selecting a game. Until the global percentages are in, no locked icons show (2020: the same). As with the Friends avatars, the name is the first line of the tooltip (2023's tooltip has no title line). It counts for the Welcome rule (2020: the same). vgui_library_achievement_progress=1 (off by default; NOT in the original client): a locked achievement that counts towards a target (e.g. "kill 10 ...") gets a third tooltip line, "\<current> / \<target>" (wording: [locale] achievement_progress), from 2023's IClientUserStats GetAchievementProgress (2020's client never showed it); it is re-read on every refresh, so it follows your progress. Achievements without a target are unchanged. Log (first five): "achievement \<name> progress - min, current, max". vgui_library_achievements_fill=1 (off by default; NOT in the original client): 2020 showed at most 18 locked achievements in the row, whatever its width; with this, as many as fit in the row's width (up to 64), the "+\<n>" box still taking the last place when some are left out. Still one row (the layout's height for it). Log: "locked achievements - as many as fit in the row". Log: "achievements for \<appid> - \<n> of \<m> unlocked, most recent "\<name>", \<k> locked shown, \<h> hidden left out (as 2020)", "view all achievements of \<appid>".

- Workshop (gamespage_details_communityfiles.layout + _workshop_details.layout + _community_file.layout): for a game whose app info marks the Workshop visible (common/workshop_visible - the client still keeps it) and that parental controls do not block (feature 2, as 2020's parental panel), a row with the Workshop banner and "Create, discover, and play content created by the Steam Community.", then up to three of the game's items, as many as fit beside it, and "Browse the Workshop" under them (steam://url/SteamWorkshopPage/\<appid>). Each item, as 2020:
  - its preview picture (resource/icon_community_preview until the picture is in, then the picture scaled to fit the frame), its title, and its rating: 0 to 5 stars (resource/\<n>_star), score x 5 rounded up when it has more than 10 votes, else none;
  - its author's avatar in the in-game / online / offline frame, when Steam has the avatar (usually friends); hovering shows the name and status (as the Friends avatars) and a click opens the author's items for the game (steam://url/SteamIDCommunityFilesPage/\<steamid>/\<appid>);
  - hovering the item shows its description (at most 300 x 90, as 2020); a click opens it (steam://url/CommunityFilePage/\<id>).

  The items come from 2020's requests, sent once per selection: EnumeratePublishedWork-shopFiles (2020's arguments), then for the first three their details (IClientUGC CreateQueryUGCDetailsRequest / SendQueryUGCRequest: title, description, author, preview address), their rating (GetCREItemVoteSummary) and the preview picture over HTTP. Only the game's app ID and the item IDs are sent. An item shows once its details are in, so items can appear a moment after selecting a game. The requests go through the client's own interfaces (their answers only come back on the client's own connection). It counts for the Welcome rule (2020: the same). Differences from 2020: the preview is kept at no more than 512 pixels wide (2020 kept the full picture - only the scaled one is shown either way); right-clicking the avatar did nothing visible in 2020 and does nothing here. vgui_library_workshop_fill=1 (on by default; NOT in the original client): 2020 showed at most three items however wide the window; with this the row shows as many as fit, up to the 10 that 2020's request returns. Details, rating and preview are asked for only for the items there is room for - widening the window asks for more. 0 = 2020's three. The banner (resource/workshop_banner) is named by the layout; with vgui_library_skin_png=1 a skin's workshop_banner.png is put in its place. Log: "workshop for \<appid> - result \<n>, \<k> returned of \<total>", "workshop item \<id> "\<title>" - author shown / not shown, preview asked for / none", "... - preview: HTTP \<status> ..." when a picture cannot be shown.

- Non-Steam (gamespage_details_nonsteam.layout): for a non-Steam shortcut or a game the client only knows by number, "Non-Steam Mod or Shortcut" with "Some detailed information on \<game> is unavailable because it is a non-Steam mod or shortcut ..."; for a shortcut marked as an OpenVR application, "OpenVR Application" and its own text (the shortcut's OpenVR flag read through IClientShortcuts GetShortcutInfoByAppID). As 2020: localized with the panel's "gamename" variable, inserted as RichText with its links, no scroll bar, as tall as the text plus GameDetailsNonSteam. ExtraVerticalSpacing. The heading takes the header art's colour (gamedetails-headerlabel-red / -green / -blue), as 2020 gave it - like the other sections' headings. Its darker box is Valve's own layout: gamespage_details_nonsteam.layout sets BackgroundStart="20 20 20 170" for it, unchanged from 2015 to 2023 (the Welcome box takes the scheme's BackgroundStart instead); a skin changes it in its copy of that layout.

- Screenshots (gamespage_details_screenshots.layout + _screenshots_list.layout): "SCREENSHOTS" and a row of your newest screenshots - the 8 most recent (the client's own screenshot list for the game, by its game ID, so non-Steam shortcuts too), each from its thumbnail file, scaled to GameDetailsScreenshots.ImageHeight (108) high, newest first, as many as fit; a "+N" box for the rest (it takes the last picture's place when it would not fit beside it), then "View all screenshots". The box and the button open the screenshot manager: 2020 opened its VGui one on the game; this uses 2023's own "View Screenshots" action, steam://open/screenshots/\<game ID>. The pictures themselves do nothing when clicked (as in 2020). Shown when the game has at least one screenshot on this computer; reloaded when that number changes.

- DLC (gamespage_details_dlc.layout): "DOWNLOADABLE CONTENT" for a game with DLC - the newest DLC's store header (the store CDN's \<id>/header.jpg, by 2023's own CDN address helper as 2020 used its own; resource/dlc_generic_header until it arrives or if it cannot be had; newer DLC have no picture at that old path - it answers 404, or a small blank grey stand-in - as their art is only under the store's store_item_assets/steam/apps/\<id>/\<hash>/, so then the store's appdetails is asked for the address it names, as the Grid view does; that address is remembered for the session, and a DLC the store names none for is not asked again. Log: "DLC \<id> header: not at the old CDN path ... - asking the store", "DLC \<id> header - the store names ...") under resource/dlc_overlay, "Latest item added: \<date>", the DLC list and "Find more DLC in Store". The list as 2020's: an installed mark, name, install state ("Installed" / "Not installed" / "Game not installed"), the Enable box (only while the game is installed and does not manage its own DLC) and "Purchased on \<date>" / "Added on \<date>", newest first. Ticking / unticking Enable enables / disables that DLC; selecting a row shows its header and date above. Below 590 pixels wide the picture and date are hidden (2020: the same). The DLC section does not count for the Welcome rule (2020 left it out too).

- News (gamespage_details_news.layout + _news_item.layout): "RECENT NEWS" with up to three posts - title, "\<date> - \<feed>" (else the author), the first 300 characters (whitespace trimmed, HTML entities decoded, links clickable) and "Read more" (opened outside Steam when the post is on another site, as 2020 flagged it), then "View all news" (steam://url/AppNewsPage/\<appid>). The posts come from Steam's news service: 2020 asked \<community CDN>/news/newsforapp/v0001/?appid=\<id>&count=3&maxlength=300 on its address helper; 2023's own helper gives the same address and the same request is made (as JSON instead of VDF - only the format of the answer differs). If that address does not answer, api.steampowered.com's ISteamNews/GetNewsForApp (the same news) is asked instead. Only the app ID is sent. Shown when at least one post came back; never for non-Steam shortcuts or unknown games (2020: the same). Log: "news for \<appid> - asking ...", "... - \<n> item(s)". Two options for it, both off by default (NOT in the original client): vgui_library_news_steam_only=1 asks only for Steam's own feeds - the developers' announcements and patch notes (feeds=steam_community_announcements,steam_updates, count=10) - and skips any other post that still comes back, so posts from news sites (in any language) are left out; the service filters by feed, not by language. Log: "news - \<n> item(s) from other feeds skipped". vgui_library_news_steam_browser=1 opens every news link ("Read more" and the links in the text) in Steam's own browser - the main window's web page, exactly as the console's "open \<url>" does (the same call: the root dialog shows navigator page web/http/\<url> and comes to the front). Steam marks even its own announcements as external, which is why they go to your default browser otherwise. (steam://openurl is not used: in the 2023 client its browser is Big Picture's and only exists while Big Picture runs.) Log: "news link \<url> - in Steam's browser".

- Cloud (gamespage_details_cloud.layout, _cloud_file.layout, pagination_panel.layout): "STEAM CLOUD", "\<n> files in the Cloud" (the "...for this application" wording for software), then one row per file: icon, name, last sync date (YYYY-MM-DD, local, as 2020 printed it) and sync state (Synced / Local changes / Remote changes / Conflict / Syncing / Unknown), ten to a page with 2020's page links (First, \<, five page numbers, >, Last, "..." where pages are skipped, "Showing \<start>-\<end> of \<total>") when there are more. Double click opens a file; right click opens its menu: Open, Open with..., Show in folder, Delete. Open runs the app with the file when the app's appinfo (config/supported_cloud_documents) gives a launch format for its extension, otherwise opens a file type Windows knows and offers "Open with" for any other. Delete asks first, then deletes the file from Steam Cloud, uploads the app's cloud state and reloads the list. 2020 showed this section ONLY for applications (software) and listed ONLY their Steam Cloud documents (file root 11) - so for games it never appeared; a hidden client setting (@bCloudDetailsEnabled, default off) lifted both limits. That is the default here too. vgui_library_cloud_all_games=1 does what the hidden setting did: the section shows for every game with Steam Cloud files, listing all of them. Either way Steam Cloud must be on for your account and for the game. It counts for the Welcome rule (2020: the same). Differences from 2020: 2020 kept only the first three characters of a file's extension when looking up its launch format and its Windows file type, so ".json" and the like never matched - the whole extension is used here; the delete question has Delete and Cancel buttons (2023's message box can no longer carry 2020's Delete-only OK command, so the client's QueryBox is used). Log: "cloud for \<appid> - \<n> file(s), \<m> listed (documents | all files)", "cloud file ... - open / open with / explore / launched with ...", "... deleted".

Skins: the header's fade mask (steam/cached/game_details_header_mask.tga) is read from the skin first (\<skin>\steam\cached\), as 2020 did; plain and run-length 32-bit TGAs are read, and a skin copy that cannot be read falls back to the stock one. Log: "header art - mask \<file> (\<w>x\<h>...)". The client adds the chosen skin (SkinV5) as a "by request only" search path, and vgui2 asks that path only for \<picture>.tga - so a skin's .png never replaces a stock picture. vgui_library_skin_png=1 (off by default; NOT in the original client): for the pictures sc_ext names itself (the DLC list's installed mark resource/dlc_installed, resource/dlc_generic_header, the header's default red / green / blue pictures, the friends' avatar borders, the Workshop items' pictures and star ratings, and the Workshop banner) the skin's .png is used where it has one. Other pictures the client's own code or the .layout files name still follow vgui2's rule. Which sections show follows 2020's page layout: each section by its own rule, and Welcome is hidden when the game has play time and another section is showing (so a game you have played that friends also play shows Friends, not Welcome; screenshots count the same way, as do Achievements, Workshop, News and Cloud). The button stays hidden for states 2020 handled through code 2023 no longer has (not owned, streaming from another PC, VR). An installed item with nothing to launch (a runtime, e.g. Steamworks Common Redistributables) has no button, as in 2020. vgui_library_uninstall_button=1 (off by default; NOT in the original client) gives it the modern library's Uninstall instead: "Uninstall..." (#Steam_RightClick_DeleteLocalContent, grey detailsbutton style), which sends CGameActions the same "DeleteApp" the list's right-click "Uninstall..." sends - so the VGui uninstall confirmation follows. Log: "uninstall button -> DeleteApp \<appid>". While a game runs, 2020's button did not change (only the list showed " - Running"); vgui_library_stop_button=1 (off by default; NOT in any VGui client) makes it "Stop", as the newer library's: it ends the game the way that library's Stop does (Apps.TerminateApp: IClientUser's TerminateGame with the game's ID, not forced - non-Steam shortcuts included), then reads "Stopping" until the game has gone (up to 30 seconds; a game that asks before quitting, or ignores the request, keeps running - as with the newer library's Stop). The words are the newer client's own (GameAction_Stop, GameAction_Terminating) in the client's language; [locale] library_stop / library_stopping in sc_ext.ini replace them. Its icon is graphics/icon_button_stop_over in place of the launch button's icon_play: the client's own "stop" glyph (the web toolbar's Stop button, a ringed X) in its bright hover picture, as light as the launch button's other icons (icon_play, icon_install, icon_buy are white) - the grey in-button X (icon_close) looked too dark beside them. It is the same picture in every state, as the launch button keeps icon_play in every state. 2023 has no stop style, so sc_ext adds one, DetailsStopButton, to gamespage_details_subheader.layout's style sheet through vgui2 (the scheme manager's style sheet for that layout, then the sheet's own loader for a "styles" section), with the launch style's stock values and that icon in each state. A skin's own launch-button look does not carry over to it: the Stop button keeps the stock look, with the skin's icon_button_stop_over picture if it has one. Log: "Stop button style added ...". Log: "Stop button -> TerminateGame \<appid> ...". The Downloads page keeps "library/downloads". List view (2020's CGamesPage_List): the VIEW icons beside the search box switch between the List and Details views again - 2023's layout still makes them, but nothing answered them. As 2020: the icons open games/list and games/details through the navigator (so Back and Forward go between views), the current view's icon is drawn selected, and the choice is remembered (2020 kept it as "gameUIPanel" in the main window's user config; 2023 still writes that key but always as 2, its only games page, so sc_ext keeps it under its own key "sc_ext_gamesview" in the same place; Details by default, as 2020). The List view is the game list filling the page (steamrootdialog_gamespage_list.layout) with 2020's columns: game logo (the game's small library logo, a placeholder until it is in), name, favorite, Steam Cloud state, status, Metascore, last played - plus the game icon, developer and size on disk, hidden by default; right-click the column headers to show or hide them. Column widths, order and visibility are kept per user (GamesPage_List/GamesList in the main window's user config, as 2020). Sorting: click a header - name, favorite, cloud, status, last played and size sort as in 2020 (2023 kept only the name sort; the others are 2020's, rebuilt); with the Recent filter the list sorts by last played, newest first, and goes back to the previous sort afterwards. Enter or a double click runs the selected game. The cloud icons and logo placeholders come from steam/cached (icon_cloud_\*.tga, listview_placeholder0-3.tga). A game list made after the client has loaded its apps (the List view's, the first time it is opened) is handed every app once, as the client's app change notifier does for a listener that asks for all of them - 2023's list only takes in apps that change after it is made, so it used to miss games until the filter changed. Log: "list view - \<n> apps passed to the new list". Collapsing or expanding a section (GAMES, TOOLS, ...) in one view does the same in the other, and in Small Mode, as 2020: the list's collapser is watched and the navigator told (2023's navigator still passes it to the games page and Small Mode; 2020's pages told it from their "CollapserChanged" handler). Log: "vgui-library: list view created", "... list view" / "details view", "... view restored from the user config", "section "\<name>" collapsed / expanded in the \<view> view

- passed to the other view".

Grid view (2020's CGamesPage_Grid, with its CGridItem and CGridItemChrome): the Grid icon opens games/grid - every game the filter shows as its store header picture, on 2023's own WrapPanel laid out by gamespage_grid.layout (justified rows, 18 px apart), sorted by name (by last played with the Recent filter, as 2020). The zoom slider beside the VIEW icons (2023's layout still has it; the navigator shows it for the Grid view only, as 2020) sizes the pictures from half to full height, 3/4 at first, and is kept in the main window's user config ("zoom", 2020's key). Pictures are only made for the games on screen (2020 also dropped them again when they scrolled away and loaded them anew when they came back; here a picture that scrolls away is kept - vgui_grid_cache_mb, 64 MB by default, about 150 pictures at the default size; past that the longest-hidden ones go; 0 = 2020's way - and a game the CDN answered 404 / 403 / 410 for is not asked again this session): a custom grid image the client knows of (userdata\\<id>\config\grid\\<appid>.png/.jpg) first, else the header the client already keeps in appcache\librarycache, else \<appid>/header.jpg from the client's CDN (2020 always asked the CDN; its HTTP cache did what the library cache does now). Newer games are not at that CDN path any more (404, or a ~1.4 KB blank grey stand-in): their art is under store_item_assets/steam/apps/\<appid>/\<hash>/header.jpg, which only the store's own entry names, so for those the store is asked (store.steampowered.com/api/appdetails?appids= \<appid>&filters=basic - only its "header_image", and only an https steamstatic.com address is followed) and the picture fetched from there. A header that came from the network is kept as appcache\librarycache\\<appid>_header.jpg (where the client keeps them; only when none is there, or only the blank stand-in), so it is not fetched again next time - vgui_grid_keep_headers=0 turns that off. A stand-in already in the library cache is passed over. Log: "grid view - \<appid>: no header.jpg at the old CDN path (...) - asking the store", "\<appid>: the store names https://...", "... (store, kept in librarycache)". Each is sized to the layout's GridView.OriginalImageWidth x Height and put on steam/cached/gridview_shadow.tga, as 2020 drew it. While a picture loads: gamespage_grid_loading.layout - a placeholder (steam/cached/gridview_placeholder_0-3.tga) with the game's name; no picture to be had (and for non-Steam shortcuts and mods): gamespage_grid_loadfailed.layout, with the game's icon. Each item takes the game's state as its style (GameItem_Installed, _Updating ..., the styles a skin can set). The cursor on a game brings up its chrome (gamespage_grid_chrome.layout): the launch label worded by 2020's rules (Play, Install, Preload, Coming Soon, Activate, Renew, Purchase) and DETAILS, which opens the Details view with that game selected (its section opened, scrolled to it); double click launches, right click opens the client's game menu; the chrome fades out when the cursor leaves. Enter runs the game under the chrome, Up / Down move the chrome to the previous / next game. "Coming Soon" is disabled, as 2020 set it, and a disabled label still sends its click, so clicking it, double-clicking the game or Enter do nothing for a game that is not out yet (log: "grid view - \<appid>: nothing to launch"). Membership follows the filter and the search box (the client's app change notifications, as 2020, and a look at the filter every second); a game's style and launch label follow its state. Custom images (2020's "Set custom image..." / "Remove custom image"): while the Grid view asks for a game's menu (right click), the menu gets 2020's extra entry - "Set custom image...", or "Remove custom image" for a game that has one - just before the favorites / hidden entries, as 2020's menu had it (2023's menu builder lost only that call; for non-Steam shortcuts it comes after View Screenshots, 2020 put it before). Set custom image opens 2020's dialog from 2023's own setcustomimagedialog.layout: type a file name or Browse (the Windows file dialog vgui2 still offers, or vgui's own if that fails, as 2020), then Set Image - the old picture is removed and the file copied to userdata\\<id>\config\grid\\<gameid>.\<its extension>, where the client looks for it, and the game's picture is reloaded. A file that isn't there (or isn't a .png/.jpg/.jpeg/.tga, the ones the client reads) shows the "try again" line instead. Remove custom image asks first (deletecustomimagedialog.layout, Continue / Cancel), then deletes the picture and the game falls back to its header. The dialogs' texts are the client's own; any it lacks are logged once ("custom images - the client's text has no #SteamUI_..."). Log: "grid view - Set custom image for \<appid>", "custom image for \<appid> set (.png)", "Remove custom image for \<appid>", "custom image for \<appid> removed". Log: "vgui-library: grid view created", "grid view - \<n> games (\<a> added, \<r> removed)", "grid view - details of \<appid>", "\<appid> selected in the details view", "grid view - shadow picture loaded / not found", "grid view - no header picture for \<appid> (HTTP ...)". If the navigator's layout made no zoom slider, one is made the way 2020's navigator made its own (new Slider(navigator, "library_zoom")), in the ZOOM label's group. The first time the Grid view is on screen, what the navigator has of the zoom controls is logged: "grid view - navigator: \<control> (class at +0x...) shown / hidden at x,y size WxH, group 0x...", "grid view - the navigator had no zoom slider - made one ...". App icons the client could not fetch (vgui_app_icon_fallback, on by default; a fix, not in 2020): the client asks \<cdn.steamstatic.com/steamcommunity/public/>images/apps/\<appid>/ \<icon>.jpg once a session for each icon it shows, and when that request brings nothing the icon stays empty everywhere (list, details header, grid, menus) for the session. Icons uploaded since are served from other paths. When the client's own request comes back empty (its handler, 2023 2862F0, is hooked; the request's context value is the appid), the other hosts are asked at once; as a fallback, while a library or downloads page is on screen, an icon still empty 20 s after the client asked for it is asked for on shared.fastly / shared.akamai.steamstatic.com (community_assets/images/apps/...), then cdn.cloudflare / cdn.akamai.steamstatic.com, and put into the client's own two icon pictures (16x16 and 32x32, corners softened as the client does), so it shows everywhere. Log: "app-icon-fallback: \<appid> - the client's request for its icon (\<hash>) brought nothing - asking other hosts", "\<appid> - icon filled in (WxH, \<host>)", "\<appid> - no host has its icon (last answer HTTP ...) - it stays empty". Icons on disk (vgui_app_icon_cache, on by default; not in 2020, which fetched every icon every session): each icon that comes in - from the client's own request or from the other hosts - is kept as appcache\sc_ext_icons\\<icon hash>.jpg, and when the client next makes that app's icon (2023 285EE0) it is filled in from there at once, then the client is told the icon changed so lists repaint it. The hash names the picture, so a game that changes its icon gets a new file. The client still sends its own request; if it comes, it simply replaces the picture with the same one. Log: "app-icon-cache: \<appid> - icon from disk" (first three), "app-icon-fallback: failed requests retried at once; icons kept in appcache\sc_ext_icons ...". Log: "vgui-library: ..." lines.

## NEWER STEAMWEBHELPER

*cef_command_map, on by default*

chromehtml.dll (the client's side of the web helper link) and steamwebhelper.exe tag every message with a number from one shared list. The webhelper in the CEF 126 install (CL 9382826) has five entries the 2023 client doesn't know, added after SetUIMode (131), so every number from there up is 5 higher. One of the shifted ones, BrowserFocusChanged (161), is the 2023 client's ToggleFindInPageDialog - that's why the find bar kept opening while typing in a page. The IME (non-Latin text input) commands, window moves/shows, the resize grip, context menus and the shutdown handshake were off as well. At startup sc_ext reads bin\cef\cef.win7x64 (or cef.win7) \steamwebhelper.exe; when it is that newer generation, it translates the numbers both ways where chromehtml sends a command and where it reads one. Commands the 2023 client has no slot for (e.g. Restart-JSContext, the process-info ones) are dropped. With the 2023 webhelper nothing changes. The in-game overlay's web browser has the same link (GameOverlayUI.exe loads the same chromehtml.dll), so with the newer webhelper steam.exe also loads sc_ext into GameOverlayUI.exe and the overlay translates too (overlay_cef_command_map, on by default; only the translation and the Friends Invisible patch run there). Only tested against the CEF 126 webhelper; other versions may number things differently. Log: "cef: ..." lines (the overlay's are tagged GameOverlayUI.exe).

**Web page file dialogs (new, untested).** A page's file picker (`<input type=file>` - Edit Profile > Avatar > Upload, attachments) goes through two messages whose fields the CEF 126 webhelper renumbered: CMsgFileLoadDialog (82) gained owning_browser_handle as field 2 (title, initialFile, accept_types, is_save moved to 3-6; choose_directory 7, filters 8 are new), and CMsgFileLoadDialogResponse (33) became browser_handle, owning_browser_handle, bsuccess, files (4) instead of browser_handle, files (2). The webhelper read the 2023 client's answer as "no success, no files", so the picked image never reached the page and nothing happened. With the command translation on, the dialog request is rewritten to the 2023 layout as it comes in (chromehtml ReadCommand) and the answer to the newer one as it goes out (PushCommand; the buffer is grown with chromehtml's CUtlBuffer::EnsureCapacity, CC6F0), with bsuccess set when files were picked and the owning browser taken from the request. Log: "cef: file dialog for browser n ... passed on in the 2023 layout", "cef: file dialog answer for browser n - k file(s), passed on in the newer layout".

## CRASH NOTES

*always on, steam.exe only*

When Steam hits a fatal-kind exception (access violation etc.), sc_ext.log gets "crash note:" lines - where it happened (module+offset), the registers, and the return addresses on the stack - so the crash can be traced. Nothing is handled or changed; Steam's own crash reporter still runs (unless crash_wer=1, below). At most 10 per run.

## CRASHES TO WINDOWS ERROR REPORTING

*crash_wer, off by default; NOT in the original client*

steam.exe only (games keep their own crash handling). With crash_wer=1 Steam's crash handling is switched off and a crash is left to Windows, so Windows Error Reporting handles it (its "has stopped working" dialog, its dump/report settings, a debugger set as AeDebug). Steam catches crashes in three places; all three are turned off:

- tier0's CatchAndWriteMiniDump wrappers (steam.exe's own copy and tier0_s.dll's), which run the code inside a catch-all that writes a minidump and ends the process: the wrapper calls the code directly instead, so the exception keeps going up;

- crashhandler.dll (Breakpad) is not loaded - tier0 and steamclient carry on without it, as they would if the file were missing;

- unhandled-exception filters (tier0's and Breakpad's) are not installed, so an unhandled exception reaches Windows' own handling.

The crash note above is still written first. Log: "crash-wer: ..." lines.

## YOUR OWN WORDING FOR SC_EXT'S TEXT

*[locale] in sc_ext.ini / sc_ext_override.ini*

Text that sc_ext itself adds to the client - not Steam's own, which comes from Steam's language files - can be reworded or translated in the [locale] section at the end of sc_ext.ini; an sc_ext_override.ini [locale] section overrides it key by key, as with the settings. A missing or empty key keeps sc_ext's default. %name% placeholders are filled in by sc_ext and may be moved or left out; an unknown one stays as written. The file may be ANSI (the system code page) or UTF-8 without a BOM; the text is passed on as UTF-8. Each key is read once, the first time it is needed - restart Steam after a change. Log: "locale: \<key> = "\<text>"" for each key that has your text. The keys are listed in sc_ext.ini, empty, with their English defaults in the comments. Text that the newer Steam client also has defaults to that client's own wording in the client's language (31 languages, from its steamui files - see langstr.h); a [locale] key replaces it in every language. Keys so far:

```
achievement_progress     the locked-achievement tooltip line of
                         vgui_library_achievement_progress; %current%, %target%;
                         default "%current% / %target%"
launch_option_remember   "Always use this option" (launch options dialog)
launch_option_ask        "Ask when starting game" (Properties > General)
launch_option_label      "Selected Launch Option" (Properties > General)
system_report_title      System Report dialog: title
system_report_subtitle   the line above the report
system_report_generating while the report is made ("please wait")
system_report_submitting while it is uploaded
system_report_submit / system_report_copy / system_report_close   the buttons
system_report_failed     the report could not be made (sc_ext's own English text)
system_report_submitted / system_report_submit_failed   the upload result
profile_year_in_review   the profile menu's Steam Replay item (vgui_profile_year_in_review);
                         default: the newer client's text in the client's language
store_personal_calendar  the Store menu's Personal Calendar item (vgui_store_personal_calendar);
                         default: the newer client's text in the client's language
```

New sc_ext text will get its key here and in sc_ext.ini as it is added.

## JOIN GAME DIAGNOSTICS

*log_join_game, on for now - log only*

The Game Info dialog's Join Game button and the friends list's Join Game both end in the server browser's CDialogGameInfo::OnConnect. sc_ext logs what that dialog knows when it is pressed (friend, server address, whether the server answered, appid, game folder, players, whether a password is needed - never the password itself) and every step it takes: the friend's rich-presence join (IClientFriends::NotifyRichPresenceJoinRequested), the game-server path (ConnectToServer -> IRunGameEngine::IsRunning / RunEngine, with the command line and its result: ok / mod not installed / app not found / not initialised) and NotifyGameServerChangeRequested for a game that is already running. Also logged: which way OnConnect will go for a friend (persona flags - flag 2 = in a joinable game -, the game the friend plays and their rich-presence "connect" value, masked like the command line: with all three it joins through rich presence, else through the server), and the dialog's questions to the server: each RequestInfo (it cancels the query still out, so every press of Join Game while the server has not answered starts the wait again), the answer with how long it took (ping, players, map), or that no answer came. Nothing is changed. Log: "join: ..." lines. 0 = not logged.

## A NEW WEB VIEW'S FIRST PAGE

*html_first_load_retry, on by default (a fix - being tested)*

A web view (vgui::HTML) asks the webhelper for its browser when it is made. An address it is given before that browser exists is kept, and sent when the browser reports it is ready. Pages that load in a brand-new web view go that way: the install wizard's EULA page (Install - \<game>, the black box) and the main window's first Store page when Store is the start page (black, no address in the address bar); later pages, sent to a browser that is already there, load fine. sc_ext notes the address sent from "browser ready"; if the browser reports nothing for it within 2 seconds (no request started, no request finished - an address change alone does not count: a new browser first reports its blank start page, and that was all the main window's first Store page got), it is sent again the client's own way (HTML::PostURL), up to 3 times. A web view that goes away is forgotten. Log: "html-load: browser ready, kept address sent: \<url>", then "... - request started after \<n> ms" when the page answers, or "... - no answer from the browser in 2 s, sent again (\<n>)". If the page still stays black, those lines show what happened. 0 = as before.

html_load_log (off by default, diagnostics) logs the first 80 web view events: every address a web view is sent (with its browser handle - -1 means no browser yet - and the SteamUI code that sent it), "browser ready" with the address kept for it, and each request started / address changed / request finished. Lines start with "html-diag:".

## PAGES OPENED WITH POST DATA (THE INSTALL EULA)

*html_post_fix, on by default (1; a fix - being tested)*

The install wizard's EULA page (Install - \<game>) opens its address with the client's language, country and "client=1" as POST data (l=...&cc=...&client=1). With the newer webhelper it stayed a black box: newer CEF refuses to start a POST in a browser whose page is not already on that site (a new browser is on about:blank) and ends the page's renderer, so nothing is drawn. Sending it as a GET loads, but the store then answers with its full page (menu bar, wishlist, ...), not the bare EULA.

```
1 (default)  the address becomes a small data: page with a form holding the same fields,
             which posts itself at once - the store gets the POST the client meant and
             answers with the bare EULA, as before
2            the data goes after a '?' in the address (a GET), as the main window's own
             pages do - loads, with the store's full page around the EULA
0            as before (black with the newer webhelper)
```

http/https addresses only. html_post_as_get=0 (the setting's first name) still turns it off. Log: "html-post: \<url> - POST sent through a form (data: page)" or "... - POST data sent as the query instead".

## INSTALL EULA: THE STORE'S HEADER HIDDEN

*html_eula_hide_store_header, off by default (NOT in any client)*

The install wizard's EULA page (Install - \<game>, store.steampowered.com/eula/...) now comes with the store's own header and menu bar (its narrow-window layout: "Menu", wishlist) above the agreement - the store sends it the same way whatever the request or user agent (tested with the client's POST and a 2023-style user agent). The newer client does not use this page any more (it shows the agreement's text itself). With html_eula_hide_store_header=1 the web views that are given such an address are noted, and each time their page reports a new address or finishes loading a small style sheet is put into it (the client's own HTML::RunJavascript) that hides the store's header, menu bar and footer; the agreement and its language picker stay, fitted to the dialog (no space left for the hidden menu, no fixed store width - the text wraps instead of running off to the right). Nothing else is changed, and other pages are left alone.

html_eula_hide_css replaces the list of what is hidden (CSS selectors, comma-separated), in case the store renames its parts. Empty uses sc_ext's list:

```
[data-featuretarget="store-menu-v7"], .StoreMenuLoadingPlaceholder, #responsive_store_nav_ctn,
#responsive_store_nav_overlay, #responsive_store_search_overlay, [data-cart-banner-spot],
.responsive_local_menu_tab, .responsive_page_menu_ctn, #global_header, .responsive_header,
#store_header, #footer, #footer_spacer, .responsive_footer
```

(Taken from the store's EULA page as served in December 2026: its menu bar is the v7 store menu, drawn by the store's script into the "store-menu-v7" placeholder; the rest are the page's other navigation parts, and the older header/footer names in case they come back.)

Log: "html-eula: ON - ...", "html-eula: \<url> - the store header will be hidden on this page", "html-eula: store header hidden (address changed / page loaded)".

## VGUI DOWNLOADS PAGE

*vgui_downloads_page, on by default with -vgui*

The 2023 client has no VGui downloads page code (CDownloadsPage, CDownloadSummaryPanel and vgui::SectionedListPanel are gone), but the main window's page navigator still reserves page 8 for "downloads", the per-game row panel (CAppDownloadPanel), the rate graph control and the layouts (resource/layout/downloadspage.layout, downloadsummarypanel.layout, appdownloadpanel.layout) are all still there. sc_ext rebuilds the page on those, one stage at a time:

```
stage 1               the page exists again: Downloads switches the main window to a
                      VGui page built from downloadspage.layout, with the summary
                      header's layout.
stage 2 (this build)  game rows: one CAppDownloadPanel per item in the client's download
                      list (the same list the CEF page shows - downloading, queued,
                      paused, completed), in that order. The old sectioned list control
                      is gone, so rows are stacked; the mouse wheel scrolls.
                      What the 2020 page did around the rows is back too:
                      - the four row displays. The 2023 row only kept "downloading" and
                        "paused" (= "Update Required" + Download Now); "in queue" and
                        "completed" (Ready to Play / Running..., "x / x" downloaded, time
                        completed) are rebuilt from the same calls the 2020 row made.
                      - the row buttons. They only post messages; the page handled them:
                        X on a finished row takes it off the list, X on a queued row takes
                        it out of the queue (it then shows Update Required), Download Now
                        moves a game to the front. As in 2020, the row that is downloading
                        has neither button.
                      - the header's Pause / Resume button: stops or restarts all
                        downloading. Shown as in 2020: Resume while downloading is off,
                        Pause while something downloads, hidden otherwise.
                      Row pictures: the row fetches <appid>/capsule_231x87.jpg from the
                      store CDN once and reads it with the client's small JPEG reader.
                      Two things then look like "no art":
                      - some capsules are large files (0.6 - 1.4 MB for a 231x87 picture);
                        the picture only appears once the download is through, several
                        seconds after the row.
                      - the reader only takes ordinary 3-component JPEGs; a capsule it
                        rejects is dropped without a word. With
                        vgui_downloads_art_fallback=1 those bytes are decoded by Windows
                        (GDI+, loaded only then) and given to the row the way its own
                        handler does it. The same switch repeats a refused request (not
                        HTTP 200) with the file name from the game's app info - first on
                        Valve's current store art host (shared.akamai.steamstatic.com/
                        store_item_assets/steam/apps/<appid>/<hashed name>), where newer
                        games' art and re-uploaded art are, then on the client's CDN.
                      - newer games: the client's CDN answers a missing capsule with a
                        small blank grey stand-in (200, under 4 KB). With the switch on
                        that picture is taken off again and the store art host is asked.
                      - an app with no capsule anywhere (Steamworks Common
                        Redistributables, some tools: 404 everywhere, and no other file
                        in its app info): with the switch on it gets the picture the Grid
                        view shows for it - the header the client keeps in
                        appcache\librarycache\<appid>_header.jpg, else <appid>/header.jpg
                        (or the app info's common/header_image) from the client's CDN -
                        scaled to 231 wide and cut to the row's 87 rows, keeping the
                        middle. Log: "- trying the header picture the library's grid
                        shows", "- the library's cached header picture (WxH) used",
                        "(header picture, client CDN)". (untested)
                      - art uploaded since 2024 is twice the size (462x174); the row
                        draws its picture 1:1, so only the top-left quarter showed. With
                        the switch on, a picture bigger than 231x87 is decoded again by
                        Windows and scaled down to 231 wide (area average) in the same
                        texture.
                      - vgui_downloads_full_capsule=1: appdownloadpanel.layout places the
                        picture at 192x85, while the row asks for capsule_231x87 and draws
                        it 1:1, so the right 39 pixels were always cut off. After the row's
                        own layout (its PerformLayout, slot 128h of the row's vtable) the
                        picture and the Workshop banner under it get 231 wide (87 tall),
                        and the controls to their right in the name and details columns
                        move right by the same; the right-hand column stays. 0 = as the
                        layout has it. (confirmed working, with the store art host
                        fallback; the scaling of 462x174 capsules is still untested)
                      The log follows each row's picture ("art for app N - request ...",
                      "- answer: ...", "- read by Windows instead ...", "after 8 s - ...").
                      Section headings: as in the 2020 list, the game that is downloading
                      sits on top without a heading, then "Queued", "Update Required (not
                      queued)" and "Completed", each only while it has rows; same sizes
                      and spacing as the old sectioned list, drawn with the heading styles
                      downloadspage.layout still carries. Left of each heading is the
                      collapse arrow: click it to fold the section's rows away and again
                      to bring them back. (2020's SectionedListPanelCollapser is gone; its
                      base class and its styles/arrow images are still in the client and
                      are used directly.)
stage 3 (this build)  the header's values, filled twice a second as the 2020 page did:
                      Current / Peak (the client's own running download statistics, shown
                      in bytes or bits per Settings > Downloads), Total (this session),
                      Disk usage (write rate of the game that is downloading), plus the
                      two lines that only show when they apply: "Throttling limited to
                      <rate>" and "Auto-downloads limited to <from> - <to>".
                      Also: LIBRARY > Downloads in the top navigation now opens this page
                      too (it asks for "library/downloads", the CEF library's own view).
stage 4 (this build)  the graph behind the header values, with its Network / Disk legend:
                      the last 100 seconds, network as bars and disk as a line, each
                      scaled to the next step of 1 KB ... 128 MB that fits. Points are
                      only added while something is downloading, so afterwards the last
                      picture stays, as it did in 2020. Built from the client's own
                      vgui::GraphPanel, placed and coloured by downloadsummarypanel.layout.
stage 5 (this build)  - the scroll bar. As vgui::SectionedListPanel did: a vertical
                        vgui::ScrollBar (the client's own, "SectionedScrollBar", width
                        from the scheme's ScrollBar.Wide) at the list's right edge, shown
                        only while the rows are taller than the list; the rows then get
                        the width left of it. Wheel, arrows and dragging all move it.
                      - row height as in 2020: the page gave the list a 120-pixel line
                        height and a row took the larger of that and its own height.
                      - Workshop rows (2020 CAppSubscriptionsDownloadPanel, built from the
                        client's own ugcdownloadpanel.layout): one per game whose
                        subscribed Workshop items the client is downloading on their own,
                        i.e. not as part of a game update, under the "Workshop" heading
                        (between "Update Required" and "Completed"). The data comes from
                        the client's subscribed-file download tracker, which 2023 still
                        keeps up to date. Shown: Updating / Paused / Ready, size done /
                        total, items done / all, progress bar, rate and time remaining
                        (every 2 s, 5-sample average), the game's logo (community CDN,
                        read by Windows like the art fallback). Buttons: pause / resume
                        (the CGameActions messages that are still there) or, once ready,
                        X to take the row away; VIEW ON WORKSHOP opens your updated
                        subscriptions for that game. As in 2020, no row for an app the
                        client does not know or a "config" app.
                      - the "Auto-updates enabled" link on a game row opens the VGui
                        Properties dialog on its Updates tab (see VGUI GAME PROPERTIES).
```

With stage 5 every part of the 2020 page is back, apart from the inner panel noted under Skins below. The Library strip (filter button + search box) shows above the page, as it did on the older VGui clients' Downloads page (2020 hid it there). The page answers the navigator the way 2020's Screenshots page did: only the strip, no view buttons or zoom. Picking a filter goes to the games list with it, as from the Library page; text typed in the search box filters the games list. Needs the VGui library page (vgui_library_page) to be on - without it the strip stays hidden on Downloads. Off (2020 look): vgui_downloads_library_strip=0. The filter button's word on Downloads (vgui_downloads_filter_text, on by default; also needs the VGui library page): the navigator sets the button's word when a filter is applied ("#steam_library_downloads" for the Downloads page is still in its code), but 2023's apply routine returns at once for the Downloads page - also when the filter menu's own Downloads item is picked - so that word is never used and the button keeps the previous filter's word ("Games", "Software"). The older VGui clients showed "Downloads" there (2020 hid the button on Downloads), which is why screenshots differ. With this on, every way to Downloads (the menu, links, Back / Forward) sets "Downloads", and going back to the library puts the games filter's word back. Off: the 2023 behaviour. Log: "vgui-downloads: the filter button reads Downloads on the Downloads page". Skins: nothing on the page is coloured, sized in type or given a font from code - all of that comes from the three layouts and steam.styles, the skin's copies when it has them. (The one colour value in the code is the "no tint" white a row's picture is drawn with, as the client's own picture code passes it.) Styles are picked by class name, so the page's panels answer with the names the 2020 page had: CDownloadsPage, CDownloadSummaryPanel, SectionedListPanel (the list, also as the rows' ancestor), CAppSectionHeader and SectionedListPanelCollapser, CAppSubscriptionsDownloadPanel (Workshop rows), and the scroll bar is a plain ScrollBar named SectionedScrollBar. Not there: 2020's inner SectionedListPanelInterior panel - a skin rule that names it finds nothing. Note that Valve's own downloadsummarypanel.layout fixes the header's background itself (colors { panelBackground = "12 27 38 255" }); a skin that does not ship that file gets Valve's dark blue header.

Off: vgui_downloads_page=0.  Log: "vgui-downloads: ..." lines.

## VGUI STEAM LIBRARY FOLDERS

*vgui_library_folders, on by default with -vgui*

Settings > Downloads > "Steam Library Folders" (CGameActions::OpenContentManagmentDialog) only asks the CEF UI for its storage page in the 2023 client. sc_ext opens the classic dialog instead, built from the client's own steam/cached/contentmanagmentdialog.res and the 2023 SteamUI's install-folder code (the same code the CEF storage page uses):

- columns Folder / Default / Installed / Used Space / Free Space, as 2020

- Add Library Folder: the VGui folder picker, then SteamUI's own add routine, with its usual messages (drive root, not empty, not writable, drive already has a library...)

- right-click a folder: Make Default Folder, Remove Library Folder (the default folder can't be removed), Repair Library Folder (the "Steam Library Repair" window; runs steamservice.exe /repairlibrary like the 2023 client and reports when it is done)

Off: vgui_library_folders=0.  Log: "vgui-library-folders: ..." lines.

## SHORTCUT ICONS WITHOUT THE ARROW

*vgui_shortcut_icon_no_overlay, off by default; NOT in the original client*

A non-Steam shortcut whose icon was chosen from an .exe (Properties > Shortcut > Choose Icon...) shows that icon with the Windows shortcut arrow: the 2020 and 2023 clients both ask the surface (vgui2_s GetIconImageForFullPath) for it with the link-overlay flag (SHGFI_LINKOVERLAY), while a shortcut's own exe, or an image file (.tga / .png), comes without it. vgui_shortcut_icon_no_overlay=1 clears that flag (one "push 1" -> "push 0" in SteamUI's shortcut-icon routine, checked before patching), so the chosen icon shows plain in the game list, the details header and the Shortcut tab. Log: "shortcut-icon-overlay: ON ...".

## END-OF-SUPPORT BANNER BELOW 0

*vgui_eol_countdown_negative, off by default; NOT in the original client*

On Windows 7 and 8 (and with -pretendeol-w7 / -w8) the main window's title bar has the button "Steam will stop running on \<OS> in \<N> days." (EOLAlert in steamrootdialog.layout, #Steam_EOLAlert). SteamUI works N out as whole days until the deadline - 2024-01-01 18:00 UTC for Windows 7 / 8 - and stops at 0 once it has passed, so the button has read "in 0 days" ever since. vgui_eol_countdown_negative=1 lets it go on counting: 1, 0, -1, -2, ... - one less every day at the same time of day, e.g. "in -1076 days". Both places in SteamUI that set the number (the main window's setup and its support-alert update) are changed, after checking their bytes; nothing else about the button changes (when it shows, its text, the page it opens). Only the VGui main window has this button. Log: "eol-countdown: ON - ... (today: \<N>)".

## VGUI GAME PROPERTIES

*vgui_properties, on by default with -vgui; work in progress*

The July 2023 SteamUI no longer contains the classic CGamePropertiesDialog: right-click > Properties (CGameActions::GameProperties) just asks the CEF UI to show its dialog. Everything the old dialog was built from is still in the 2023 client, though: the vgui::PropertyDialog / PropertyPage / Frame classes in SteamUI.dll, the gameproperties_\*.layout files and the #Steam_GameProperties_\* strings. sc_ext replaces GameProperties() and assembles the dialog from those 2023 parts, following how the 2020 client built it. No files from an older client are loaded. Restored so far:

1. The dialog: "\<game> - Properties" title, Close button, remembered position, one window per game.

2. General tab, from the 2023 client's own gameproperties_general.layout:
   - Homepage / Developer / Manual links (appinfo extended/homepage, developer, developer_url, gamemanualurl)
   - "Enable the Steam Overlay while in-game"  -> config %d\OverlayAppEnable (refused with the client's own message if the overlay is off client-wide)
   - "Use Desktop Game Theatre ..."             -> config %d\DisableLaunchInVR
   - Set launch options...    -> the 2023 client's native CGameLaunchParametersDialog
   - Create desktop shortcut  -> the 2023 client's CGameActions::CreateDesktopShortcut
   - Steam Input per-game dropdown -> config %d\UseSteamControllerConfig (saved when the dialog closes; takes effect on the next game launch)

   Hidden, because the 2023 client has nothing behind them: External Signup, the family-sharing notice and the per-game Big Picture overlay dropdown (that per-game setting no longer exists in 2023).

3. Updates tab, from the 2023 client's own gameproperties_updates.layout:
   - Automatic updates dropdown (always / only on launch / high priority) with its explanation text -> IClientAppManager Get/SetAppAutoUpdateBehavior
   - "View \<game> update history" link (steam://updatenews/\<appid>)
   - Background downloads dropdown (follow global setting / always / never) -> IClientAppManager Get/SetAppAllowDownloadsWhileRunningBehavior; the first entry names your global default, as 2020 did
   - Steam Cloud: per-game checkbox -> IClientRemoteStorage Is/SetCloudEnabledForApp, usage line from GetQuota; the section only appears for games with a cloud quota (and without appinfo ufs/hidecloudui), and the "Visit Settings / Downloads + Cloud" link only when Steam Cloud is off for your account

   Dropdowns apply as soon as you pick an entry; the checkbox when you click it. The interface pointers are only used if they are steamclient's own IPC proxies for those interfaces (checked at run time); otherwise those controls are left off.

4. Local Files tab, from the 2023 client's own gameproperties_localfiles.res:
   - "Disk usage: N MB on drive X:" and "Current content BuildID" (IClientAppManager GetAppContentInfo / GetAppInstallDir); "Disk usage: none" when not installed
   - Browse local files...        -> opens the install folder in Explorer
   - Backup game files...         -> the 2023 client's native backup wizard
   - Delete local content...      -> the 2023 client's own VGui confirmation box (CGameActions' native uninstall-confirm handler, used by the 2023 client when no CEF UI has registered for it); on OK the client's own uninstall runs
   - Verify integrity of game files... -> the 2023 client's native verify

   Backup and Verify are greyed out unless the game is fully installed and not running, as in 2020; the tab refreshes itself every couple of seconds.
   - Move install folder...       -> the "Move Install Folder" dialog, rebuilt (the 2023 client still has its layout steam/cached/movelibrarydialog.res, its strings and IClientAppManager CanMoveApp / MoveApp / GetMoveAppProgress / CancelMoveApp; only the 2020 dialog class is gone). As in 2020: the button only shows for an installed game with files on disk that the client says can be moved (CanMoveApp, as the 2023 CEF page asks it); the dialog names the game's current library folder and offers the other library folders; Move Folder starts the move, shows a progress bar and turns Close into Cancel; at the end it says how many files were moved or why it failed, in the client's own update-error words (the 2023 client reports a move's result as an app-update error code, 0 = no error; 2020's was a different code). One move dialog at a time.

5. Language tab, from the 2023 client's own gameproperties_language.res (only for games that list more than one language, as in 2020):
   - dropdown of the game's languages (IClientAppManager GetAvailableLanguages, named with the client's own #SteamUI_Selection_\* strings), current one selected (GetCurrentLanguage); picking one applies it right away (SetCurrentLanguage) and Steam downloads that language's content
   - greyed out while the game is running

6. Betas tab, from the 2023 client's own gameproperties_betas.res (only for games with betas, public or private, as in 2020):
   - dropdown: "NONE - Opt out of all beta programs" + the game's betas as "\<branch> - \<description>" like the 2020 client, current one selected (the 2023 client's own CSteamApp::GetBetas / GetActiveBeta); picking one opts in right away through CSteamApp::SetBeta, and the result line says whether it worked
   - beta access code box + "Check Code": IClientAppManager::CheckBetaPassword; the answer (callback 1280020) shows "Access code correct ..." and the private beta is added to the list, or "Beta access code invalid."
   - dropdown greyed out while the game is running

7. DLC tab, from the 2023 client's own gameproperties_dlc.res (only for games with DLC, as in 2020): the list of your DLC with Item / Install / Acquisition Method / State columns (the Install checkbox column is left out for games whose appinfo says depots/AppManagesDLC = 2, as in 2020), built on the 2023 client's own ListPanel and CSteamApp data; ticking/unticking Install calls IClientAppManager::SetDlcEnabled; the list is rebuilt whenever the tab is shown; "View available downloadable content for this product" opens the store's DLC page.

8. Shortcut tab - the whole dialog for a non-Steam shortcut, as in 2020 (one tab, "Shortcut"), from the 2023 client's own steam/cached/gameproperties_shortcuts.res, page class CSubGamePropertiesShortcutPropertiesPage:
   - Name / Target / Start In, filled from IClientShortcuts GetShortcutInfoByAppID (the 2023 client's own interface; its reply is read as the CMsgShortcutInfo it is)
   - the shortcut's icon, 32x32 over IconPlaceholder: 2020's ResetData took the large icon from CSteamApp's shortcut-icon routine and its Paint drew it in that label's bounds; here an ImagePanel, moved onto those bounds in the page's PerformLayout (once the .res settings are applied), draws the same icon (an .exe's own icon, an image file, or graphics/streaming_shortcut_32), looked up again while the dialog is open so a newly chosen icon appears
   - "Run this as an OpenVR application" check box (IsVRShortcut)
   - Change...: the 2023 client's VGui file picker ("Add a Game", All Files / Program Files (\*.exe), started in the target's folder); the pick goes through SetShortcutFromFullpath, as in 2020
   - Choose Icon...: the same picker with Image Files (\*.tga,\*.png) added, started in the icon's (else the target's) folder; SetShortcutIcon, an .exe quoted, as in 2020
   - Set launch options... -> the same launch options dialog as on General

   Name, Target, Start In and the OpenVR box are saved with Close (2020's ApplyChanges: SetShortcutAppName / SetShortcutExe / SetShortcutStartDir / SetOpenVRShortcut); a picked target or icon is saved right away and the fields show the new values. The Steam Play controls in that .res file show as they did in 2020; nothing in the 2020 page handled them.

All tabs of the 2020 dialog are now restored. Opening it on a given tab: CGameActions::GamePropertiesPage (the "GamePropertiesPage" message - a Downloads row's "Auto-updates enabled" link sends it - and steam:// gameproperties/\<appid>/\<page>) also went straight to the CEF dialog in 2023; it now opens this dialog and switches to the tab named, as the 2020 dialog's SetActivePage did (general, update(s), localfiles, language(s), betas, dlc; anything else leaves it on the tab it shows). The right-click "DLC" item (CGameActions::ViewDLC) also went to the CEF dialog in 2023; as in 2020 it now opens this dialog on its DLC tab (a game without DLC has no DLC tab, so the dialog stays on the tab it shows, as in 2020). Off: vgui_properties=0 (Properties then opens the CEF dialog again). Log: "vgui-properties: ON ..." at startup, "vgui-properties: opened for \<appid> (\<name>, \<type> or non-Steam shortcut)", "IClientShortcuts ready" (once, when the first non-Steam game is shown), "shortcut \<appid> saved / target picked / icon picked" and "General page for ..." per dialog, plus one line per setting changed. A "mismatch" / "does not match" line means a different SteamUI build and nothing was changed.

## STEAMSTUB GAMES

*redirect_skip_steamstub, on by default*

Games wrapped in Valve's SteamStub DRM (e.g. Wolfenstein: Youngblood, many id Tech / Bethesda titles) check the steamclient they load and refuse the import-patched steamclient(64)_ext.dll with "Application load error 3:0000065432". The redirect is a single registry value (ActiveProcess\SteamClientDll[64]), so sc_ext hooks the process launch (CreateProcessInternalW, which CreateProcess, CreateProcessAsUser and ShellExecute all go through): when the exe being launched has a SteamStub ".bind" section, that value points at the original signed steamclient until the game exits, then goes back to the _ext copy. Other games keep the adapters as before.

- Games started through their own launcher: if the launched exe is a plain one in a steamapps folder and another .exe next to it is SteamStub-wrapped, the original steamclient is used too, and kept for a minute after the launcher exits (the game it started loads steamclient after that).

- Games started from their exe (outside Steam): the registry still names the _ext copy, so the game loads it - and sc_ext with it, before SteamStub's check. sc_ext then hands the launch to Steam (a message-only window, "sc_ext_stub_relay", in steam.exe): Steam starts the same exe with the same command line and working folder through the bypass above, and the first process ends before SteamStub can refuse the _ext copy. Steam only accepts it for a SteamStub exe under a steamapps folder, once per exe in 30 s. Log: "redirect: SteamStub exe started outside Steam - Steam starts it again ..." from the game, then Steam's "... was started outside Steam ..." and "... started again by Steam (pid N)". (The game's exe is recognised from the file: once SteamStub runs, its in-memory headers no longer list the .bind section.) SteamStub itself may then restart the game through Steam once more - a short-lived second steam.exe in the log and a second "is SteamStub-wrapped" launch are normal.

- redirect_skip_steamstub=0 turns auto-detection off (and the relay with it).

- redirect_exclude=\<exe names> forces the same for specific exes (e.g. a launcher whose game lives in another folder). Default: csgo.exe PlayGTAV.exe GTA5.exe GTA5_BE.exe GTA5_Enhanced.exe GTA5_Enhanced_BE.exe. GTA V (Legacy and Enhanced) with BattlEye: BattlEye blocks the _ext steamclient, a modified copy without Valve's signature ("Blocked loading of file: ...\\steamclient64_ext.dll"), and the game then asks for activation; its launcher (PlayGTAV.exe), the BattlEye launchers (GTA5_BE.exe, GTA5_Enhanced_BE.exe) and the games (GTA5.exe, GTA5_Enhanced.exe) get the original, signed steamclient instead. CS:GO (AppID 4465480) starts in Trusted Mode, which only lets Valve-signed DLLs into the game; the _ext steamclient is a modified copy without Valve's signature, so with it CS:GO stops at start-up with "FATAL ERROR: Failed to connect with local Steam Client process!". With the original, signed steamclient it starts in Trusted Mode as usual (-insecure would also start it, but turns Trusted Mode and VAC off). The game then runs without sc_ext's game-side features, which it does not need.

Caveat: a non-SteamStub game started WHILE a bypassed one is running also gets the original steamclient (no adapters) for that session. Log: every launch gets one line - "redirect: \<exe> is SteamStub-wrapped - launching with the original steamclient", "... starts from a folder with SteamStub-wrapped ...", "redirect: launch \<exe> - not SteamStub-wrapped, keeps the _ext steamclient", or "could not read the exe (error N)" - and later "redirect: last bypassed game exited". No line at all for a game launch means the launch was not seen; send the log.

**Game servers and Steam's PATH entry (strip_steam_path; confirmed fix - Project Zomboid's hosted server starts with it).** Steam puts its own folder at the front of its PATH when it starts (steamclient's CSteamEngine, 2023 x86 6F1B70, "%s;%s"), and every game it starts inherits that PATH. A game server set up through steam_api (SteamGameServer_Init) first loads steamclient64.dll / steamclient.dll by bare name - Windows' normal DLL search: the exe's folder, the system folders, the current folder, then PATH - and only if that finds nothing does it use Steam's registry entry (ActiveProcess\SteamClientDll64), which sc_ext points at steamclient64_ext.dll. So such a server finds Steam's own unmodified 2023 steamclient through PATH and gets no adapters; when its SDK asks for an interface the 2023 client lacks (SteamClient021 and later), its Steam setup fails. Project Zomboid's hosted (co-op) server - a java.exe the game starts from the game folder - stops two seconds in that way: GameServer calls SteamGameServer.Init after the mod scan and, when it returns false, shuts down without a message; the game reports "Server has stopped during launch (NormalTermination)". The dedicated server is not affected (it ships its own current steamclient64.dll, found in its folder before PATH), nor is current Steam (its steamclient has the new interfaces).

With a game listed in strip_steam_path, sc_ext takes Steam's folder off that game's own PATH as it loads there (entries compared without quotes or a trailing backslash, case-insensitively). What the game starts afterwards inherits that PATH, so the hosted server finds no steamclient on the way, falls through to the registry entry and loads sc_ext's copy (its "sc_ext loaded" line then shows up in sc_ext.log, from java.exe); a server the game runs in its own process does the same. Only the listed game's environment changes - not Steam's, not other programs'. A game with its own steamclient in its folder still uses that one. Default: ProjectZomboid64.exe ProjectZomboid32.exe; * = every game; empty = off. Log: "strip-steam-path: \<exe> - Steam's folder taken off PATH (n entries) ..." or "... is not on PATH, nothing to change".

## LIBRARY ART

*fix_library_art.py, bundled in this package root*

Newer titles' library art (grid capsule, detail-page logo/hero) comes up blank on this client: it reads only the old appinfo "library_assets" section (no hash) and builds the legacy hashless CDN URL, which 404s. The real per-asset hash is already in the client's own appinfo under "library_assets_full". This script reads it, downloads each asset from the modern

```
https://shared.steamstatic.com/store_item_assets/steam/apps/<appid>/<hash>/<name>
```

path, and writes it into appcache\librarycache\ under the flat names this client expects (\<appid>_library_600x900.jpg, _library_hero.jpg, _logo.png). The client honours pre-placed cache files, so the art then shows.

Run it (needs Python; it reaches the live CDN, so run it on your machine):

```
python fix_library_art.py "C:\path\to\steam1"
  --all       every app in appinfo (owned-but-not-installed too), not just
              your installed/cached library
  --force     overwrite existing cache files
  --dry-run   preview without downloading
```

It only fetches what's missing, so re-run it after installing new games. Restart Steam / refresh the library afterward.

## CHROME://FLAGS

*tools\patch_libcef_flags.py, optional*

Steam's browser runs CEF in Alloy mode, which only serves the chrome:// pages on a fixed list in libcef.dll (accessibility, blob-internals, chrome-urls, credits, gpu, histograms, license, net-internals, version, webrtc-internals, webui-hosts, ...). "flags" is not on it - CEF's limit, not Steam's. The script points the list's "sandbox" entry at a "flags" string already in the DLL (one pointer; chrome://sandbox stops working instead). Needs Python + pefile:

```
python patch_libcef_flags.py libcef.dll libcef.patched.dll
```

then, with Steam closed, put the output in place of bin\cef\cef.win7x64\libcef.dll (cef.win7 on 32-bit Windows). Keep the original. Re-run it after swapping CEF files; --undo puts "sandbox" back. chrome://flags may only display under Alloy (what you set there may not be applied at startup - steamwebhelper command-line switches always work). "--only flags,extensions" also adds chrome://extensions, but that page opens without working under Alloy, so it is off by default; --undo removes it again.

## INSTALL

*into your frozen 2023 Steam folder, e.g. ...\steam1*

Back up the originals first. Then copy everything from steam_root\ in:

```
steam.exe                 original + startup-verify skip + imports sc_ext.dll
steamclient.dll           original 32-bit client, Authenticode stripped
                          (this is what Steam itself loads)
steamclient_ext.dll       original 32-bit client + sc_ext.dll import  (games)
steamclient64_ext.dll     original 64-bit client + sc_ext64.dll import (games)
sc_ext.dll / sc_ext64.dll the extension itself
sc_ext.ini                settings
```

Optional, not shipped: sc_ext_override.ini in the same folder, same [sc_ext] section. Any key it defines (even with an empty value) takes precedence over sc_ext.ini; keys it does not define come from sc_ext.ini as usual. Meant for development - keep your own settings there so a new package's sc_ext.ini can be copied over without losing them. The log says "config: sc_ext_override.ini present" when it is used. You must also supply, in the same folder:

```
libzstd.dll               32-bit, from the official zstd release zip (win32)
                          (needed only for ZSTD depot downloads)
libzstd64.dll             64-bit libzstd.dll from the release's win64 zip, renamed
                          (needed only by 64-bit game servers that download
                          Workshop items themselves, e.g. Project Zomboid's
                          hosted server)
```

How it wires up: steam.exe loads sc_ext.dll at startup; sc_ext repoints the ActiveProcess registry so games load the \*_ext steamclient copies (which pull sc_ext in), while Steam itself uses the plain nosig steamclient.dll. Starting a modern client once rewrites that registry value back — fully reversible.

## NOT INCLUDED

- A newer CEF/Chromium: the web tabs and the overlay browser stay on the 2023 build (a newer steamwebhelper can be dropped in - see NEWER STEAMWEBHELPER).

- Anything that changes the login components.

- Anything that gets around VAC or other anti-cheat checks.

- The Big Picture per-game overlay and the Family Sharing notice in Properties: the 2023 client's dialog resources and code no longer have them.

## REBUILD

**tools\\** — add_import.py, patch_steam_exe.py (regenerate the patched binaries from your own original 2023 DLLs), plus the full sc_ext source and two build scripts:

```
build_mingw.sh  — llvm-mingw (clang) build; the one used here.
                  Needs MinHook sources (licence: THIRD_PARTY_NOTICES.txt)
                  and the Steamworks SDK
                  1.65a headers in tools\sdk\steam\.
build.sh        — original zig-cc build (kept for reference).
```

- sc_ext.dll / sc_ext64.dll import only kernel32 + user32.
- langstr.h holds the newer client's strings sc_ext uses (made by gen_langstr.py from that client's steamui folder; langmap.txt maps languages to its files).
- build_mingw.sh stamps a version (\<UTC date>.\<build of that day>, kept in build_number.txt) into version.h and into each DLL's version resource (needs llvm-rc).
- The -no-browser code is the "-no-browser : show the client's OWN native 'browser disabled' page" section of sc_ext.cpp (ArmNoBrowserUI, steam.exe only).

**steamtest\\** — steamtest32/64.exe + source: probes the client and exercises every adapted interface.

## THIRD-PARTY NOTICES

*THIRD_PARTY_NOTICES.txt, next to this file*

sc_ext.dll and sc_ext64.dll are built with MinHook by Tsuda Kageyu, which includes the Hacker Disassembler Engine (HDE32/HDE64) by Vyacheslav Patkov. Both are under BSD 2-clause licences, whose full text, as the licence requires, is in THIRD_PARTY_NOTICES.txt. Keep that file with the DLLs when passing them on.

## VERSION

Each DLL carries a version resource (Explorer > Properties > Details: File version, and "built \<time>" in Comments), and the first line sc_ext writes to sc_ext.log in every process says which one is running and from where, e.g.

```
sc_ext loaded (x86) - version 2026.12.11.1, built 2026-12-11 21:41 UTC - C:\...\sc_ext.dll
```

so a log shows at a glance whether a new DLL was actually picked up.
