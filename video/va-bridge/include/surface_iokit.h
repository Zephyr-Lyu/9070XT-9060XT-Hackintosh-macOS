#pragma once
#include "bridge.h"
#include <IOSurface/IOSurface.h>
/* Requires a valid, retained IOSurface object owned by the caller. No lookup by
 * global ID, no surface allocation and no display/GPU command. Compiled only. */
int n48_surface_lock_view(IOSurfaceRef, struct n48_nv12_view *);
int n48_surface_unlock(IOSurfaceRef);
