#include <Lunex.h>
#include <Core/EntryPoint.h>

#include "Editor/Code/CodeCheck.h"
#include "EditorLayer.h"
#include "Panels/CompileProjectPanel.h"
#include "Project/Export/GameExporter.h"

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
			// The editor reads its shaders, fonts and icons from its folder: started from its .exe (or a shortcut)
			// the working folder is another one
			if (const std::filesystem::path engine = GameExporter::FindEngineDirectory(); !engine.empty()) {
				std::error_code ec;
				if (!std::filesystem::equivalent(engine, std::filesystem::current_path(ec), ec)) {
					std::filesystem::current_path(engine, ec);
					LNX_LOG_INFO("Editor folder: {0}", engine.string());
				}
			}
			// Lunex-Editor --compile-project <project.lunex>: exports the game without opening a window
			if (CompileProjectPanel::IsCommandLineRequest(args.Count, args.Args)) {
				const int code = CompileProjectPanel::RunFromCommandLine(args.Count, args.Args);
				Log::Shutdown();
				std::exit(code);
			}
			if (CodeCheck::IsCommandLineRequest(args.Count, args.Args)) {
				const int code = CodeCheck::RunFromCommandLine(args.Count, args.Args);
				Log::Shutdown();
				std::exit(code);
			}
			return Lunex::CreateScope<LunexEditor>(args);
		}
}