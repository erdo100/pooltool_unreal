// Owner: C1 (link). The entry point below is frozen; everything else in Link/ is C1's.
//
// C1 builds the real IPtLink here: WebSocket client (WebSockets module, no compression,
// messages up to PtProtocol::MaxMessageBytes), the game-mode server process
// (python -m ptserver --once --log-file ... --numba-cache-dir ..., paths from
// PtRuntimePaths of C10, the PTSERVER_PORT= line within 30 s), restart and resume
// with hello.session after a crash, and the viewer/export requests (show,
// render_frames) with their binary frames.

#pragma once

#include "CoreMinimal.h"
#include "Core/PtLink.h"

/** The WebSocket link, not yet connected; null until C1 implements it (then the mock stands in). */
POOLTOOLUE_API TSharedPtr<IPtLink> PtCreateWebSocketLink();
