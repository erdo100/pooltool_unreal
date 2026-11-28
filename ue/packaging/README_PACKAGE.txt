PoolToolUE: pooltool with an Unreal Engine front end
=====================================================

A playtest build. The physics and the rules are pooltool's
(https://github.com/ekiefl/pooltool). They run in a local Python server that the
game starts and stops itself and that only this computer can reach (127.0.0.1).
Picture, sound and controls are made with Unreal Engine 5.8.
Source, build guide and issues: https://github.com/erdo100/pooltool_unreal
(branch unreal).


What you need
-------------
- Windows 10 or 11, 64-bit, with a graphics card that does Direct3D 12
  (tested on a laptop RTX 4070 with 8 GB).
- A mouse with a wheel, and a keyboard. About 1.3 GB of disk.
- Nothing else: Python and its packages are bundled in PtRuntime\.
  If Windows reports a missing VCRUNTIME or MSVCP DLL, install
  Engine\Extras\Redist\en-us\vc_redist.x64.exe.


Start
-----
1. Unpack the folder somewhere you can write to (not under Program Files),
   with a short path such as your Downloads folder or C:\Games. The deepest
   file inside is 125 characters below the folder, and Windows stops at 260
   unless long paths are switched on.
2. Once: run PtRuntime\warm_numba_cache.cmd. pooltool compiles its physics for
   this place, which takes half a minute to two minutes, and keeps the result
   in %LOCALAPPDATA%\pt\nc. Without this step the first game start shows
   "Connecting to the server" for up to two minutes.
3. Start PoolToolUE.exe. If it closes within the first second, start it again
   (a rare graphics crash at start-up is known).

In the game, h shows the keys. The full guide, with every key and the feedback
that helps most, is ue_port/PLAYTEST.md in the repository.


What it writes
--------------
- Settings, the server's log and its sessions: %LOCALAPPDATA%\pooltool_unreal\
- The physics compile cache: %LOCALAPPDATA%\pt\nc\
- The game's log: PoolToolUE\Saved\Logs\ in this folder
To remove the game, delete this folder and those two folders.


Known limits of this build
--------------------------
- A Development build: the window title says so, and the log is verbose.
- No undo. A pocketed ball disappears after its last movement.
- No mouse sensitivity setting, no gamepad, Windows only.
- Pool and snooker cloths keep their colours; only the carom tables have
  styles and cloth colours.


Licences
--------
- pooltool and this port: Apache License 2.0, see LICENSE.txt.
- Python and the bundled packages: their licence files under PtRuntime\python\
  (LICENSE.txt, and each package's .dist-info folder).
- Unreal(R) is a trademark or registered trademark of Epic Games, Inc. in the
  United States of America and elsewhere. Unreal(R) Engine, Copyright 1998-2026,
  Epic Games, Inc. All rights reserved.
- Portions of this software are copyright (C) The FreeType Project
  (http://www.freetype.org). All rights reserved. See NOTICES.txt.
