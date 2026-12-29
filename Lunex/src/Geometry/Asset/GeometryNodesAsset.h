#pragma once

/**
 * @file GeometryNodesAsset.h
 * @brief A geometry node graph saved on disk (.lugeo). Entities use it through the
 * GeometryNodesComponent; its Group Input sockets are the parameters each entity can change.
 */

#include "Core/Core.h"
#include "Graph/NodeGraph.h"

#include <filesystem>
#include <memory>
#include <string>

namespace Lunex::GeometryNodes {

	inline constexpr const char* kAssetExtension = ".lugeo";

	class GeometryNodesAsset {
	public:
		std::string Name;
		std::filesystem::path Path;
		std::shared_ptr<Graph::NodeGraph> Graph;

		bool Save();
		std::string FileText() const;   // what Save writes
		static Ref<GeometryNodesAsset> Load(const std::filesystem::path& path);
		// Shared by path: the editor and every entity see the same graph; reloaded when the file
		// changes on disk and nobody edited it here
		static Ref<GeometryNodesAsset> GetOrLoad(const std::filesystem::path& path);
		// The changes made here are thrown away: the next GetOrLoad reads the file
		void Forget() { m_LoadedTime = {}; if (Graph) m_SavedVersion = Graph->GetVersion(); }
		// A graph that passes its input geometry through (Group Input -> Group Output)
		static Ref<GeometryNodesAsset> CreateNew(const std::filesystem::path& path);

	private:
		std::filesystem::file_time_type m_LoadedTime{};
		uint64_t m_SavedVersion = 0;
	};

}
