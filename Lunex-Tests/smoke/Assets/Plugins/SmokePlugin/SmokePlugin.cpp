#include "LunexPlugin.h"
#include "SmokeService.h"

class SmokePlugin : public Lunex::Plugin {
public:
    void OnLoad() override {
        s_Service.Twice = [](int v) { return v * 2; };
        RegisterService("Smoke.Service", &s_Service);
        AddCommand("smoke", "smoke: answers", [](const std::string&) { return std::string("SMOKE ok the plugin's command answers"); });
        Log("SMOKE ok the plugin loaded");
    }

private:
    static inline SmokeService s_Service{};
};

LUNEX_PLUGIN(SmokePlugin)
