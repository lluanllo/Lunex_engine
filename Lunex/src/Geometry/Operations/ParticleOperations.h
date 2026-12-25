#pragma once

/**
 * @file ParticleOperations.h
 * @brief Where the particles of an emitter are born, from the geometry it is given.
 */

#include "Geometry/Data/GeometrySet.h"

namespace Lunex::Geo::ParticleOperations {

	// Points where particles of `source` can be born, with their attributes: its faces sampled by area (`surface`; or else
	// its vertices), its curves along their length and its points. Empty source: one point at the origin.
	// `jitter`: radius of the space between the samples of a surface
	GeometrySet BirthPoints(const GeometrySet& source, bool surface, size_t count, uint32_t seed, float& jitter);

}
