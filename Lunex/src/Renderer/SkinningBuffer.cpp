#include "stpch.h"
#include "SkinningBuffer.h"

#include "Renderer/StorageBuffer.h"
#include "Resources/Animation/Animation.h"
#include "Scene/Components/MeshComponents.h"

#include <algorithm>

namespace Lunex::SkinningBuffer {

	// What hair and pieces move with has more matrices than a skeleton (HairChains.h: the most it makes, and a skeleton)
	static constexpr size_t kMostMatrices = 256 * 12 + MAX_BONES;

	static int s_DebugBone = -1;
	void SetDebugBone(int bone) { s_DebugBone = bone; }
	int GetDebugBone() { return s_DebugBone; }

	int Upload(const std::vector<glm::mat4>* bones) {
		if (!bones || bones->empty()) return 0;

		static Ref<StorageBuffer> s_Buffer;
		if (!s_Buffer) {
			s_Buffer = StorageBuffer::Create(static_cast<uint32_t>(kMostMatrices * sizeof(glm::mat4)), Binding);
		}

		size_t count = std::min<size_t>(bones->size(), kMostMatrices);
		s_Buffer->SetData(bones->data(), static_cast<uint32_t>(count * sizeof(glm::mat4)));
		s_Buffer->BindForRead(Binding);
		return 1;
	}

	int UploadWind(const MeshComponent& mesh) { return mesh.Wind && mesh.DrawnModel()->Sways() && Upload(mesh.Wind.get()) ? 2 : 0; }

	int UploadFor(const MeshComponent& mesh, const std::vector<glm::mat4>* bones) {
		// (hair and pieces have bones, but no skeleton)
		return mesh.Pieces || mesh.DrawnModel()->IsSkinned() ? Upload(bones) : UploadWind(mesh);
	}

} // namespace Lunex::SkinningBuffer
