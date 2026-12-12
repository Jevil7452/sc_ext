# Steam Client Extensions - For a better client
A project targeting the 2023-07-10 Steam client with 2 primary goals:
- Bring it up to modern standards by implementing Steam API v023 and other surrounding APIs/features
- Restore the more performant and customizable VGui interface

Rebuilt based on old code and leftover layout files, with selected newer/older/custom features hand-picked and added.

Enable Watch > Custom > Releases to know when a new release comes out.

# Features and other notes

See README1.MD in this repo for detailed info.

# Installation

The installation can be split into four primary steps. Steps X-X: Installation of the Steam client, steps Y-Y: Installation of SCE, 

1. Install the 2023-07-10 Steam client
I recommend doing this in another folder. You may copy steam.exe from your current Steam client, then run it with the following flags to get Steam to download the old client:
`-forcesteamupdate -forcepackagedownload -overridepackageurl http://web.archive.org/web/20230711162631if_/media.steampowered.com/client -exitsteam`
2. Block updates
Create a steam.cfg file with the following content:
```
BootStrapperInhibitAll=enable
```
3. Start the client and log in normally one time.
The non-React Login dialog doesn't function, and for the time being, it is left intentionally non-functional.
4. Download the latest sc_ext_package.zip from the Releases in this repo, and extract its steam_root contents into the folder where you installed the 2023-07-10 Steam client, overriding all of the contents of the folder
5. Download the latest Win32 version of libzstd.dll from https://github.com/meta/zstd/releases and place it in the folder.
This is required for ZSTD downloads to work.
6. Take a look at the extrafiles folder in this repo for some extra files you may wish to install.
(list of files goes here)
7. Create a sc_ext_override.ini file in the root of Steam's folder and refer to the Configuration section to find out how to use it.

# Updating 

Download the latest sc_ext_package.zip and replace all of the files.

# Configuration 

All of the settings are explained within sc_ext.ini. This section will have explanations and visuals later, with a GUI Config Tool planned as well.

Due to the nature of the development, settings in sc_ext.ini will get updated often, with the entire file getting updated afterwards. To prevent your changes from being lost, make edits in sc_ext_override.ini, by copying the key you want to set and setting it to your desired value there.

Example:
```[sc_ext]
force_args=-vgui -nofriendsui -dev -forcevguimarketing

[locale]
achievement_progress=Postęp: %current% z %target%
```

# Bugs 

Report them here in the Issues tab. Send the game if it is relevant, however if it is not a free game you'll most likely want to also upload the log file. Delete the old file and let it create a new one, reproduce the bug and upload it here.

You can also DM me on Discord (`krisskross1225#0`) however this option is NOT recommended.

# Roadmap

As far as I am aware, most, if not all of VGui has been restored to the state it has been in the 2020 Steam client. Some features from older/newer clients, and even some custom features, will be handpicked and added as well.

# AI Disclosure 

Every piece of code has been created using AI. However, no change made by the AI is left untested before being released.
