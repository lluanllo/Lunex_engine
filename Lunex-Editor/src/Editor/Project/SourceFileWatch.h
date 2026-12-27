#pragma once

/**
 * @file SourceFileWatch.h
 * @brief Images (of materials, skies, sprites, particles and the interface), materials and models that another program changes (a painting or modeling program, git, a text editor)
 * are read again while the editor runs: everything that uses them shows the change. The files are looked at on another
 * thread, once a second.
 */

#include "Core/Core.h"
#include "Renderer/Texture.h"

#include <filesystem>
#include <functional>
#include <future>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace Lunex {

	class MeshAsset;
	class Scene;
	struct ModelData;

	class SourceFileWatch {
	public:
		// A mesh asset whose model file has changed, with the new model: the entities that have the old one take it
		std::function<void(const Ref<MeshAsset>&)> OnModel;

		// Once per frame, before anything is drawn. `scene`: the one on screen (may be null). Models wait while it is not
		// being edited: bodies and cloths were made from the ones they have
		void Update(float deltaSeconds, Scene* scene, bool editing);
		// Another project
		void Reset();

	private:
		enum class Kind { Texture, Material, Model };
		struct File {
			std::string Path;
			Kind What = Kind::Texture;
			bool Data = false, Color = false;   // of a texture: the ways it is used in materials
			bool Whole = false;                 // of a texture: also as it is (sprites, particles, the interface, the sky)
			std::shared_ptr<Texture2D::DecodedImage> Image;   // of those, once it has changed
			std::string Asset;                  // of a model: its .lumesh
			std::filesystem::file_time_type Time{};
		};
		struct Seen {
			std::filesystem::file_time_type Time{};      // of what is loaded
			std::filesystem::file_time_type Changed{};   // of what was found the last time: read when it stays the same
		};

		struct ReadModel { File Source; Ref<ModelData> Data; };

		static std::vector<File> InUse(Scene* scene);
		void Compare(const std::vector<File>& files);
		static void ReadTexture(const File& file, Scene* scene);
		// The geometry nodes of the scene that read this image on the CPU
		static bool ReadInGeometry(const std::string& path, Scene* scene);
		static void ReadMaterial(const File& file);
		void ReadModels();
		void TakeModel(ReadModel& read);

		std::unordered_map<std::string, Seen> m_Seen;
		std::future<std::vector<File>> m_Looking;     // with the times
		std::future<std::vector<File>> m_Preparing;   // textures that were changed, compressed meanwhile
		std::vector<File> m_Changed;                  // to be prepared
		std::vector<File> m_ChangedModels;            // to be read
		std::future<std::vector<ReadModel>> m_Reading;
		float m_Timer = 0.0f;
	};

}
