#pragma once

/**
 * @file RigAsset.h
 * @brief A rig setup as a file (.lurig): bone rotation modes, constraints, IK limits, drivers
 * and custom properties, by bone name. Rig components link to it, so every character with
 * the same skeleton shares one rig.
 */

#include "Assets/Core/Asset.h"
#include "Animation/Rig/RigSetup.h"

namespace Lunex {

	class RigAsset : public Asset {
	public:
		RigAsset();
		explicit RigAsset(const std::string& name);

		AssetType GetType() const override { return AssetType::Rig; }
		static AssetType StaticType() { return AssetType::Rig; }

		Anim::RigSetup Setup;
		float FrameRate = 24.0f;

		void MarkEdited() { m_Version = NextVersion(); MarkDirty(); }
		// Changes whenever the setup changes (edits or a reload from disk)
		uint64_t GetVersion() const { return m_Version; }

		bool SaveToFile(const std::filesystem::path& path) override;
		static Ref<RigAsset> LoadFromFile(const std::filesystem::path& path);
		std::string ToText() const;
		bool FromText(const std::string& text);

		static Ref<RigAsset> GetOrLoad(const std::filesystem::path& path);

	private:
		static uint64_t NextVersion();
		uint64_t m_Version = 1;
	};

}
