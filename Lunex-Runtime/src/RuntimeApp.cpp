#include <Lunex.h>
#include <Core/EntryPoint.h>

#include "GameBoot.h"
#include "RuntimeLayer.h"

#include "RHI/Vulkan/Streamline/FrameGeneration.h"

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
		// Streamline has to be in place before the Vulkan context starts
		RHI::Vk::FrameGeneration::Request(boot.FrameGeneration != 0);
		return CreateScope<LunexRuntime>(boot, GameBoot::GraphicsArgs(args, boot));
	}

}
