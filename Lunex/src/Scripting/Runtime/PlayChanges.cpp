#include "stpch.h"
#include "PlayChanges.h"

#include "GameSettings.h"
#include "GameWorld.h"

namespace Lunex::PlayChanges {

	void Undo() {
		GameWorld::Undo();
		GameSettings::Undo();
	}

}
