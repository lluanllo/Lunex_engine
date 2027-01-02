#pragma once

/**
 * @file Lichen.h
 * @brief Lichens: colonies that grow on what carries them (a trunk, branches, rocks). Each one takes its shape from an
 * aggregate grown once on a flat sheet (open diffusion limited aggregation, Desbenoit and others 2004) and is then laid on
 * the surface: rosettes of lobes, cracked crusts with their discs, or tufts of forking straps that hang.
 */

#include "Nature/Builder.h"

#include <vector>

namespace Lunex::Nature {

	struct Workshop;
	struct Piece;

	enum class LichenForm { Rosette, Crust, Tuft };

	// Colonies of `part` on the triangles of `carriers`; no one starts inside another, of this part or of an earlier one
	void MakeLichens(Workshop& w, const Part& part, const std::vector<const Piece*>& carriers);

}
