#pragma once
#include "runtime/gs/gs_types.h"
#include <optional>

// VIF1 and VU1 are separate chips on the console. While the game runs, their display lists are worked off on a
// thread of their own; whatever else touches their state, the GIF or the GS calls ps2SyncGeometry first.
// Off until the game starts, so tests and tools keep the plain sequential order.
void ps2EnableGeometryThread(bool enabled);
bool ps2OnGeometryThread();
// Waits until every queued list is done. Returns at once on the geometry thread or with nothing queued.
void ps2SyncGeometry();
// True while lists are still being worked off.
bool ps2GeometryBusy();
// The vblank since the last thing sent to the GS, if there was one; and its place among what is sent.
std::optional<GSPresentationRequest> ps2TakeVBlankMark();
void ps2QueueVBlankMark(const GSPresentationRequest &mark);
