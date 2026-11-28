// Owner: D4 (pocket drops and balls in the air). The demo scene of -PtDemo=Pocket
// (WAVE_C.md section 7): a golden shot played on its table, seeked to chosen times, with a
// camera that shows the pocket or the flight, one log line per frame for the screenshot tool.
//
//   -PtDemo=Pocket -PtMock                 pool_pot, the pocket the ball drops into
//   -PtDemoShot=<fixture>                  pool_pot (default), pool_off_table, snooker_pot, ...
//   -PtDemoTimes=0.2,0.3,0.36              seconds from the strike, one picture each
//                                          (default: a few that show the drop or the flight)
//   -PtDemoView=pocket|low|wide|flight|top the camera (default pocket; flight for a ball that
//                                          leaves the table), or
//   -PtDemoCam=<azimuth>,<elevation>,<distance cm>[,<look-at height cm>[,<fov>]] relative to
//                                          the look-at point: azimuth in degrees from the
//                                          world X axis, towards Y
//   -PtDemoPocket=<id>                     the pocket the camera looks at (default: the one
//                                          nearest to where a ball ends below the cloth)
//   -PtDemoAt=<x>,<y>                      look at this point (pooltool metres) instead
//   -PtDemoFrontLight                      add a light from the camera's side (no shadows)
//                                          and a stronger sky (default: the level's light only)
//
// It logs "[Pocket] frame <n> t=<time>" once the poses of that time were on screen for a
// few frames: take the pictures with `screenshot.ps1 -WaitLog '[Pocket] frame' -EachLog
// -Count <n>`. "[Pocket] demo done" follows the last.

#pragma once

#include "CoreMinimal.h"

class UPtTableSubsystem;
class UWorld;

namespace PtPocketDemo
{
	/** Build the demo: table, balls, camera, the shot loaded and stepped through. */
	void Run(UWorld& World, UPtTableSubsystem& Tables);
}
