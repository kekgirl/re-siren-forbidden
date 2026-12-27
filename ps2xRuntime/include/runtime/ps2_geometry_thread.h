#pragma once

// VIF1 and VU1 are separate chips on the console. While the game runs, their display lists are worked off on a
// thread of their own; whatever else touches their state, the GIF or the GS calls ps2SyncGeometry first.
// Off until the game starts, so tests and tools keep the plain sequential order.
void ps2EnableGeometryThread(bool enabled);
bool ps2OnGeometryThread();
// Waits until every queued list is done. Returns at once on the geometry thread or with nothing queued.
void ps2SyncGeometry();
// True while lists are still being worked off.
bool ps2GeometryBusy();
