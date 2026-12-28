#include "stpch.h"
#include "ComponentSerializerEntries.h"

namespace Lunex::ComponentSerializers {

	const std::vector<ComponentSerializer>& All() {
		using namespace Entries;
		// The order of the scene files written so far: keeps saved scenes stable in version control
		static const std::vector<ComponentSerializer> all = {
			Tag(), Transform(), Camera(), SpriteRenderer(), Group(), Blueprint(), Cloth(), Cable(), Destructible(), SoftBody(), Water(), Field(), LooseGround(), Decal(), RenderStyle(), PostProcessZone(), Ragdoll(), Joint(), UIElement(), UICanvas(),
			AudioSource(), AudioListener(), AudioReverbZone(), AudioParameter(), Music(), NetworkObject(), ParticleSystem(), Animator(), CircleRenderer(),
			Rigidbody2D(), BoxCollider2D(), CircleCollider2D(),
			Rigidbody3D(), BoxCollider3D(), SphereCollider3D(), CapsuleCollider3D(), MeshCollider3D(),
			CylinderCollider3D(), ConeCollider3D(), CharacterController3D(),
			Mesh(), Material(), Light(), Texture(), Script(), Relationship(), Environment(), Text(),
			GeometryNodes(), Nature(), Hair(), Terrain(), Volume(), GasDomain(), GasSource(), BoneAttachment(), Rig(), Armature(), SkinWeights(), ShapeKeys(),
			GameplayTags(), Interactable(), Interactor(), BehaviorTree(), Sequence(), Hidden(), PrefabLink(),
			NavMeshVolume(), NavModifier(), NavLink(), NavObstacle(), NavAgent(), Perception(),
			Curve(), Route(), Footsteps(),
		};
		return all;
	}

}
