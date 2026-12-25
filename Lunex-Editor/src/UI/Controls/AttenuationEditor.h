#pragma once

/**
 * @file AttenuationEditor.h
 * @brief How loud a sound is by distance: usual distances to start from, the curve with its two distances
 * dragged on it, and the rest of the 3D settings below. The same for a source and for an audio asset.
 */

#include "Audio/AudioAsset.h"

namespace Lunex::UI {

	// `listener`: distance it is being heard from now, marked on the curve (< 0: not sounding). True when something changed
	bool AttenuationEditor(AudioSpatial& spatial, float listener = -1.0f);

}
