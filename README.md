# Saints Row 2 (Xbox 360) - PC recompilation

Saints Row 2's Xbox 360 program (title ID 545107FC), recompiled from PowerPC to native x86-64 with the
ReXGlue SDK, so it runs on Windows without an emulator.

**This repository holds no game code and no game data.** The game program is generated and compiled on your
own PC from your own disc. You need your own Saints Row 2 Xbox 360 disc as an `.iso` (retail disc, no title
update; `default.xex` SHA-1 56cba9189d6ded13a60fe4b9ac4c29b2ab34b0f8). Downloaded disc images are not supported.

## Install
**RecompLauncher:** add the game, give it your `.iso`, tick "Build tools", press Set Up. The first build takes
about an hour and needs about 40 GB free.

**By hand:** download the setup package from Releases, then

    Prepare.cmd -Iso:D:\path\saintsrow2.iso -AcceptVsLicense
    Play.cmd

`-AcceptVsLicense` lets setup install Visual Studio Build Tools and LLVM when they are missing (one Windows
administrator prompt) and means you accept Microsoft's Visual Studio licence terms.

## What you get
- 60 fps (the console ran at 30), three picture presets: Fast (720p + FXAA), Balanced, Sharp (2x2 + FXAA).
- Corrected lighting on the fast renderer, colour grading and vignette options.
- Dev menu (F2, or click both sticks): cheats, vehicle spawner, every weapon including the vehicle-mounted
  ones on foot, unlocks, car jump and air control.

## Known limits
- 50-65 fps in the open city, more indoors. Occasional stutter.
- Only the disc version above is supported. No title update, no DLC, no online.
- If setup fails, the reason is in `install.log` beside the setup package.

## Credits
Recompilation, renderer fixes and dev menu: Hayden (DuckyNerdball).
ReXGlue SDK by Tom Clay and contributors (derived from Xenia), using sp00nznet's `saintsrow` branch plus
`sr2-recomp/patches/rexglue-sdk.patch`. Project layout and setup script follow sp00nznet/saintsrow (MIT).
Disc extraction uses sp00nznet/360tools. Saints Row 2 belongs to its rights holders; this project is not
affiliated with or endorsed by them.
