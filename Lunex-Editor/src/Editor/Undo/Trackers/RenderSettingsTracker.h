#pragma once

/**
 * @file RenderSettingsTracker.h
 * @brief Watches the render settings (PostProcessRenderer::GetConfig: raster, path tracer and
 * post processing) as one block.
 */

#include "Editor/Undo/UndoTracker.h"
#include "Renderer/PostProcess/PostProcessRenderer.h"

#include <memory>

namespace Lunex {

	class RenderSettingsTracker : public UndoTracker, public std::enable_shared_from_this<RenderSettingsTracker> {
	public:
		bool IsAlive() const override { return true; }
		bool Check(UndoHistory& history) override;
		void Rebase() override { m_HasLast = false; }

	private:
		void Restore(const PostProcessConfig& config);

		bool m_HasLast = false;
		PostProcessConfig m_Last;
	};

}
