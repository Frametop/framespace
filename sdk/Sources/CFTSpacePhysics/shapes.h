// A body's shape in Jolt's, from the pieces ftspace_physics.h gives (shapes.cpp).
#pragma once
#include "ftspace_physics.h"

#include <Jolt/Jolt.h>
#include <Jolt/Physics/Collision/Shape/Shape.h>

// The shape of `n` pieces together, for a body that moves by itself (`dynamic`) or not. Never
// null: with no pieces, or none that can be made, a speck, and `nothing` is set.
JPH::ShapeRefC FtpShape(const ftp_shape *pieces, uint32_t n, bool dynamic, bool &nothing);
