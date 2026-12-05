#include "stpch.h"
#include "ProjectThumbnailCapture.h"

#include "Editor/Viewport/CameraPreviewRenderer.h"
#include "Project/ProjectThumbnail.h"
#include "Scene/Scene.h"
#include "Scene/Entity.h"
#include "Renderer/Framebuffer.h"
#include "Renderer/Vulkan/VulkanSceneRenderer.h"
#include "RHI/RHI.h"

namespace Lunex {

	void ProjectThumbnailCapture::Capture(const std::filesystem::path& projectDirectory, Scene& scene, CameraPreviewRenderer& preview,
		const Framebuffer& viewport, const EditorCamera& editorCamera) {
		const std::filesystem::path out = ProjectThumbnail::GetPath(projectDirectory);
		Entity camera = scene.GetPrimaryCameraEntity();
		if (camera) preview.Render(scene, camera, editorCamera);

		if (RHI::GetCurrentAPI() == RHI::GraphicsAPI::Vulkan) {
			// A copy of the view, read back once the GPU finished the frame
			Ref<Texture2D> snapshot = VulkanSceneRenderer::Get().SnapshotOutput(camera ? CameraPreviewRenderer::VulkanViewID : 0);
			if (!snapshot) return;
			VulkanSceneRenderer::ReadbackWhenReady(snapshot, [out](std::vector<uint8_t>&& pixels, uint32_t w, uint32_t h) {
				ProjectThumbnail::SaveFromPixels(pixels.data(), w, h, out);
			});
			return;
		}

		const Framebuffer& source = camera ? *preview.GetFramebuffer() : viewport;
		ProjectThumbnail::SaveFromTexture(source.GetColorAttachmentRendererID(0), source.GetSpecification().Width,
			source.GetSpecification().Height, out);
	}

}
