Saints Row 2 (Xbox 360) - PC recompilation, setup package

This package contains no game files and no game program. It builds the game on your PC from your own
Xbox 360 disc image (.iso) of Saints Row 2 (retail disc, no title update).

With RecompLauncher: install, give it your disc image on the setup screen, wait for the build, press Play.
By hand:  Prepare.cmd -Iso:D:\path\saintsrow2.iso     then     Play.cmd

Needs: Windows 10/11 x64, a CPU with AVX2, about 40 GB free and an internet connection. First setup takes
about an hour. The build tools (Git, CMake, Ninja, Python, Visual Studio 2022 Build Tools with C++, LLVM/clang 20 or
newer) are installed for you when they are missing: tick "Build tools" on the setup screen, or add -AcceptVsLicense
by hand, and approve the one Windows administrator prompt. Ticking it accepts Microsoft's Visual Studio licence terms.

In game: F2 (or click both sticks on a controller) opens the dev menu. F3 shows the debug overlay.
If setup fails, the reason is in install.log in this folder.
