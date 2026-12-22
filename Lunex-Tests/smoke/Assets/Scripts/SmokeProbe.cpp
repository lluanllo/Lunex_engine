#include "../../../../Lunex-ScriptCore/src/LunexScriptingAPI.h"
#include "../Plugins/SmokePlugin/SmokeService.h"

#include <string>

// CI smoke test of the runtime: this script was compiled on the machine running it (g++ on Linux,
// MSVC on Windows), the plugin too; physics, the frame loop and the plugin's service work.
// Logs "SMOKE ok <what>" / "SMOKE FAIL <what>".

namespace Lunex {

    class SmokeProbe : public Script
    {
    public:
        void Start() override
        {
            Say("ok the script started");
            m_Crate = FindEntity("Crate");
            Check(m_Crate != nullptr, "the scene has the crate");
            if (m_Crate) m_StartY = TransformOf(m_Crate).GetPosition().y;
            // Loading a ragdoll adds an animator, and the file brings its own: it closed the engine
            Check(FindEntity("Ragdoll") != nullptr, "an entity with a ragdoll and an animator loads");
            const SmokeService* smoke = Service<SmokeService>("Smoke.Service");
            Check(smoke != nullptr && smoke->Twice && smoke->Twice(21) == 42, "the plugin's service answers");
        }

        void Update() override
        {
            if (++m_Frames != 90) return;
            if (m_Crate) {
                const float y = TransformOf(m_Crate).GetPosition().y;
                Check(y < m_StartY - 0.3f, "physics: the crate fell (" + std::to_string(m_StartY) + " -> " + std::to_string(y) + ")");
            }
            Say("done");
        }

    private:
        void Say(const std::string& text) { debug.LogWarning("SMOKE " + text); }
        void Check(bool ok, const std::string& what) { Say((ok ? "ok " : "FAIL ") + what); }

        void* m_Crate = nullptr;
        float m_StartY = 0.0f;
        int m_Frames = 0;
    };

}

extern "C"
{
    LUNEX_API uint32_t Lunex_GetScriptingAPIVersion() { return Lunex::SCRIPTING_API_VERSION; }
    LUNEX_API Lunex::IScriptModule* Lunex_CreateModule() { return new Lunex::SmokeProbe(); }
    LUNEX_API void Lunex_DestroyModule(Lunex::IScriptModule* module) { delete module; }
}
