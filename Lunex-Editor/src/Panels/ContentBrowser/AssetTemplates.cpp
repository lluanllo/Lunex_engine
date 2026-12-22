#include "stpch.h"
#include "AssetTemplates.h"

#include <sstream>

namespace Lunex::AssetTemplates {

	std::string Scene(const std::string& name) {
		return "Scene: " + name + "\nVersion: 3\nEntities:\n";
	}

	std::string Script(const std::string& className) {
		return R"(#include "../../Lunex-ScriptCore/src/LunexScriptingAPI.h"

using namespace Lunex;

// Attach this script to an entity with a ScriptComponent.
// This entity: transform, rigidbody (2D), rigidbody3d, character, material, particles, light, camera,
//   text, sprite, ragdoll, audio (any other entity: TransformOf(e), LightOf(e), CameraOf(e)...; FindEntity("Name"))
// The game: input, time, debug, ui, save, scene (names, hierarchy, raycasts), world (sky, fog),
//   settings (any project option by path, e.g. "PostProcessPreferences.Exposure"), deltaTime
class )" + className + R"( : public Script
{
public:
    // Public variables show up in the inspector once registered in Start()
    float Speed = 5.0f;

protected:
    void Start() override
    {
        RegisterVar("Speed", &Speed);
        debug.Log(")" + className + R"( started");
    }

    void Update() override
    {
        Vec3 move;
        if (input.IsKeyDown(LNX_KEY_W)) move.z -= 1.0f;
        if (input.IsKeyDown(LNX_KEY_S)) move.z += 1.0f;
        if (input.IsKeyDown(LNX_KEY_A)) move.x -= 1.0f;
        if (input.IsKeyDown(LNX_KEY_D)) move.x += 1.0f;

        if (move.LengthSquared() > 0.0f)
        {
            move = move.Normalized() * Speed;
            if (rigidbody3d.Exists())
            {
                // Physics-driven: keep vertical velocity (gravity), drive XZ
                Vec3 v = rigidbody3d.GetLinearVelocity();
                rigidbody3d.SetLinearVelocity(Vec3(move.x, v.y, move.z));
            }
            else
            {
                transform.Translate(move * deltaTime);
            }
        }
    }

    void OnDestroy() override
    {
    }
};

LUNEX_REGISTER_SCRIPT()" + className + R"()
)";
	}

	std::string Material(const std::string& name, uint64_t id) {
		std::stringstream ss;
		ss << "Material:\n";
		ss << "  ID: " << id << "\n";
		ss << "  Name: " << name << "\n";
		ss << "Properties:\n";
		ss << "  Albedo: [1, 1, 1, 1]\n";
		ss << "  Metallic: 0\n";
		ss << "  Roughness: 0.5\n";
		ss << "  Specular: 0.5\n";
		ss << "  EmissionColor: [0, 0, 0]\n";
		ss << "  EmissionIntensity: 0\n";
		ss << "  NormalIntensity: 1\n";
		ss << "Textures:\n";
		ss << "Multipliers:\n";
		ss << "  Metallic: 1\n";
		ss << "  Roughness: 1\n";
		ss << "  Specular: 1\n";
		ss << "  AO: 1\n";
		return ss.str();
	}

	std::string Prefab(const PrefabFromMesh& p) {
		std::stringstream ss;
		ss << "Prefab:\n";
		ss << "  Name: " << p.Name << "\n";
		ss << "  Description: Prefab created from mesh " << p.MeshName << "\n";
		ss << "  RootEntityID: " << p.EntityID << "\n";
		ss << "  UUID: " << p.PrefabID << "\n";
		ss << "  OriginalTransform:\n";
		ss << "    Position: [0, 0, 0]\n";
		ss << "    Rotation: [0, 0, 0]\n";
		ss << "    Scale: [1, 1, 1]\n";
		ss << "Entities:\n";
		ss << "  - EntityID: " << p.EntityID << "\n";
		ss << "    Tag: " << p.Name << "\n";
		ss << "    LocalParentID: 0\n";
		ss << "    LocalChildIDs: []\n";
		ss << "    Components:\n";
		ss << "      - Type: TransformComponent\n";
		ss << "        Data: \"0,0,0;0,0,0;1,1,1\"\n";
		ss << "      - Type: MeshComponent\n";
		ss << "        Data: \"4;1,1,1,1;" << p.MeshID << ";" << p.MeshPath << ";\"\n";
		ss << "      - Type: MaterialComponent\n";
		ss << "        Data: \"0;;0;1,1,1,1;0;0.5;0.5;0,0,0;0\"\n";
		return ss.str();
	}

}
