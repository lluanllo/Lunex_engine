#include <Lunex.h>
#include <Core/EntryPoint.h>

#include "EditorLayer.h"
#include "Panels/CompileProjectPanel.h"

#include <cstdlib>

namespace Lunex {
	class LunexEditor : public Application {
		public:
			LunexEditor(ApplicationCommandLineArgs args)
				: Application("Lunex Editor", args) {
				PushLayer(new EditorLayer());
			}
			
			~LunexEditor() {
			}
		};
		
		Lunex::Ref <Lunex::Application> Lunex::CreateApplication(ApplicationCommandLineArgs args) {
			// Lunex-Editor --compile-project <project.lunex>: exports the game without opening a window
			if (CompileProjectPanel::IsCommandLineRequest(args.Count, args.Args)) {
				const int code = CompileProjectPanel::RunFromCommandLine(args.Count, args.Args);
				Log::Shutdown();
				std::exit(code);
			}
			return Lunex::CreateScope<LunexEditor>(args);
		}
}