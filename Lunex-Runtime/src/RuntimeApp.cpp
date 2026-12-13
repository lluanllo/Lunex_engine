#include <Lunex.h>
#include <Core/EntryPoint.h>

#include "GameBoot.h"
#include "RuntimeLayer.h"

/**
 * Lunex-Runtime: the program a compiled game runs (Compile Project copies it as <Game>.exe).
 * It unpacks <Game>.lnxpak, opens the project inside and plays the start scene in a window.
 */

namespace Lunex {

	class LunexRuntime : public Application {
	public:
		LunexRuntime(const GameBoot& boot, ApplicationCommandLineArgs args)
			: Application(boot.Title, args) {
			PushLayer(new RuntimeLayer(boot));
		}
	};

	Ref<Application> CreateApplication(ApplicationCommandLineArgs args) {
		GameBoot boot;
		std::string error;
		if (!GameBoot::Prepare(args, boot, error)) {
			GameBoot::ShowError(error);
			Log::Shutdown();
			std::exit(1);
		}
		return CreateScope<LunexRuntime>(boot, GameBoot::GraphicsArgs(args));
	}

}
