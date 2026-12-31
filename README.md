# Steam Client Extensions - For a better client
A project targeting the 2023-07-10 Steam client with 2 primary goals:
- Bring it up to modern standards by implementing Steam API v023 and other surrounding APIs/features
- Restore the more performant and customizable VGui interface

Rebuilt based on old code and leftover layout files, with selected newer/older/custom features hand-picked and added.

Enable Watch > Custom > Releases to know when a new release comes out.

# Features and other notes

See README1.MD in this repo for detailed info.

# Installation

1. Install the 2023-07-10 Steam client

I recommend doing this in another folder. Visit the following link and download the 2023-07-10-2.7z file.

https://mega.nz/folder/GRlSCZwY#0qCL7SJkYllwkSr8RAZMYg/folder/jA0EWThJ

After the download, put the files in one folder and extract them all.

2. Block updates

Create a steam.cfg file with the following content:
```
BootStrapperInhibitAll=enable
```
3. Start the client and log in normally one time.

The non-React Login dialog doesn't function, and for the time being, it is left intentionally non-functional.

4. Download the latest sc_ext_package.zip from the Releases in this repo, and extract its steam_root contents into the folder where you installed the 2023-07-10 Steam client, overriding all of the contents of the folder

5. Download the latest Win32 and x64 versions of libzstd.dll from https://github.com/meta/zstd/releases and place it the 32-bit version as-is in the folder, and rename the 64-bit version to libzstd64.dll and place it in the folder as well.

Note: Versions other than 1.5.7 were not tested. If downloads fail with newer versions, create an issue for it.

This is required for ZSTD downloads to work.

6. Take a look at the extrafiles folder in this repo for some extra files you may wish to install.

* bin\cef\cef.win7x64 - 64-bit CEF 126, with a modification to let it open chrome://flags. You'll need to extract libcef.7z, which is also patched to allow going to chrome://flags
* friends\FriendsDialog.res - adds a Maximize button to the Friends dialog
* package\steam_client_win32.manifest - removes the version number from the manifest so some features can continue working
* resource\layout\appdownloadpanel.layout - fixes the sizing of the placeholder image before the actual game banner gets loaded
* resource\layout\gamespage_details_nonsteam.layout - fixes the coloring so that it matches other sections of the Details page
* resource\layout\gamespage_grid.layout - disables smooth scrolling in the grid view of the library
* resource\layout\screenshotmanager.layout - disables smooth scrolling in the screenshot manager
* resource\layout\uinavigatorpanel.layout - corrects a misalignment between the game library and the search box
* resource\menus\steam.menu - modified version of the Steam menu layout file, check comments inside of file for details
* steam.cfg - a steam.cfg to block updates, the same one whose creation is described above

7. Create a sc_ext_override.ini file in the root of Steam's folder and refer to the Configuration section to find out how to use it.

The old client can coexist with the modern client and its library, however you will need to log in again to the new client after having used the old client.

# Updating 

Download the latest sc_ext_package.zip and replace all of the files.

# Configuration 

All of the settings are explained within sc_ext.ini. This section will have explanations and visuals later, with a GUI Config Tool planned as well.

Due to the nature of the development, settings in sc_ext.ini will get updated often, with the entire file getting updated afterwards. To prevent your changes from being lost, make edits in sc_ext_override.ini, by copying the key you want to set and setting it to your desired value there.

Example:
```
[sc_ext]
force_args=-vgui -nofriendsui -dev -forcevguimarketing

[locale]
achievement_progress=Postęp: %current% z %target%
```

My personal recommendations for some settings:

`dpi_scaling_option_win7=0` - disables a non-functional DPI Scaling option on Windows 7, unless your system has this function it requires

`vgui_settings_voice=0` - reveals a hidden page without text

`vgui_settings_classic_ingame=0` - reveals the old In game page

`vgui_library_software_art=1` - adds backgrounds to software in the library

`vgui_library_video_art=1` - adds backgrounds to videos in the library

`vgui_library_uninstall_button=1` - adds an Uninstall button to items that had nothing to launch, like runtimes

`vgui_library_news_steam_only=1` - limits the news section to only show Steam's own feeds, more closely resembling the behavior of modern clients

`vgui_library_news_steam_browser=1` - opens news items in the Steam builtin browser

`vgui_library_skin_png=1` - if using a skin, this lets most PNG files located in the skin's folder take precedence over the Steam originals

`vgui_library_cloud_all_games=1` - this lets the otherwise rarely seen Cloud section show up for any game which has a cloud save stored

`vgui_library_achievement_progress=1` - shows achievement progress as the third line

`vgui_grid_cache_mb=128` - increases the size of the cache for the grid view

`vgui_shortcut_icon_no_overlay=1` - removes the shortcut overlay icon for non-Steam games

`vgui_menu_system_report=1` - brings up a recreation of the System Report dialog from the modern Steam clients, acting similiarly to the way it does there

`log_join_game=0` - logs pressing the Join Game button in the Game Info dialog, only there for diagnosing an issue. Not needed for most users

`log_interfaces=0` - logs general interface requests, only required for error reports

`vgui_library_stop_button=1` - adds the Stop button to running games

`vgui_smallmode_tools_filter=1` - adds the Tools filter to small mode's library filters

`vgui_smallmode_downloads_filter=1` - adds the Downloads filter to small mode's library filters

`vgui_friends_snooze=1` - adds Snooze as a selectable status

`workshop_keep_removed_items=1` - keeps removed/banned items from the Workshop on disk

`html_eula_hide_store_header=1` - removes the Store's header from EULA dialogs

`vgui_settings_hide_library=1` - removes the redundant CEF Library settings section

`vgui_jumplist_options=1` - adds more customization options to the taskbar jumplist settings

`vgui_profile_year_in_review=1` - add the Year in Review option to the profile menu

`vgui_store_personal_calendar=1` - add the Personal Calendar option to the store menu

# Theming

Since this project restores the old VGui user interface, most VGui skins should work with this too.

Some places where you can find skins:

* https://gamebanana.com/mods/cats/1577

# Bugs and feature requests

Report them here in the Issues tab. Send the game if it is relevant, however if it is not a free game you'll most likely want to also upload the log file. Delete the old file and let it create a new one, reproduce the bug and upload it here.

Feature requests are welcome too, they can be for a feature missing that was there in original VGui clients, a feature from the CEF clients, or an entirely new feature not seen in any client.

If a game fails at startup, it's worth trying to add it to `redirect_exclude` in sc_ext_override.ini or/and `no_browser_game_browser_override_*` if using no_browser=1, before assuming the game won't work at all. Even if you manage to get it working, create an issue anyways, so it can get added as a default setting.

You can also DM me on Discord (`krisskross1225#0`) however this option is NOT recommended.

# VAC and known issues.

The project's safety with VAC-enabled servers, or other anti-cheats, is not guaranteed. I would not recommend joining VAC protected servers or a game protected by anti-cheat solution's server.

CS2 will refuse to launch unless -insecure is passed to its command line flags. This will not be fixed, it is an intentional design of CS2.

Any anti-cheat system that checks the integrity of files will most likely flag the modified steamclient.

# Roadmap

As far as I am aware, most, if not all of VGui has been restored to the state it has been in the 2020 Steam client. Some features from older/newer clients, and even some custom features, will be handpicked and added as well.

# Credits

The following people's work was used here:
tsudakageyu/minhook - MinHook, licensed under BSD 2-clause.
Valve Corporation - Steamworks SDK Headers, client files modified later on, CEF build.

# AI Disclosure 

Every piece of code has been created using AI. However, no change made by the AI is left untested before being released.
