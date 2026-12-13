#pragma once

/**
 * @file ProjectThumbnailCapture.h
 * @brief The cover of the project in the launcher (and of version control commits): what the
 * primary camera sees, or the viewport when the scene has no camera. Requested a few frames
 * ahead (after a project opens or a scene is saved) so the picture is the rendered scene.
 */

#include <filesystem>

namespace Lunex {

	class Scene;
	class Framebuffer;
	class EditorCamera;
	class CameraPreviewRenderer;

	class ProjectThumbnailCapture {
	public:
		void RequestIn(int frames) { m_FramesLeft = frames; }
		// True on the frame the capture is due
		bool Tick() { return m_FramesLeft > 0 && --m_FramesLeft == 0; }

		static void Capture(const std::filesystem::path& projectDirectory, Scene& scene, CameraPreviewRenderer& preview,
			const Framebuffer& viewport, const EditorCamera& editorCamera);

	private:
		int m_FramesLeft = -1;
	};

}
