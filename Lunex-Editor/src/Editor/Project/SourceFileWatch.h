#pragma once

/**
 * @file SourceFileWatch.h
 * @brief Images and materials that another program changes (a painting program, git, a text editor) are read again while
 * the editor runs: everything that uses them shows the change. The files are looked at on another thread, once a second.
 */

#include <filesystem>
#include <future>
#include <string>
#include <unordered_map>
#include <vector>

namespace Lunex {

	class Scene;

	class SourceFileWatch {
	public:
		// Once per frame, before anything is drawn. `scene`: the one on screen (may be null)
		void Update(float deltaSeconds, Scene* scene);
		// Another project
		void Reset();

	private:
		enum class Kind { Texture, Material };
		struct File {
			std::string Path;
			Kind What = Kind::Texture;
			bool Data = false, Color = false;   // of a texture: the ways it is used
			std::filesystem::file_time_type Time{};
		};
		struct Seen {
			std::filesystem::file_time_type Time{};      // of what is loaded
			std::filesystem::file_time_type Changed{};   // of what was found the last time: read when it stays the same
		};

		static std::vector<File> InUse();
		void Compare(const std::vector<File>& files);
		static void ReadTexture(const File& file, Scene* scene);
		// The geometry nodes of the scene that read this image on the CPU
		static bool ReadInGeometry(const std::string& path, Scene* scene);
		static void ReadMaterial(const File& file);

		std::unordered_map<std::string, Seen> m_Seen;
		std::future<std::vector<File>> m_Looking;     // with the times
		std::future<std::vector<File>> m_Preparing;   // textures that were changed, compressed meanwhile
		std::vector<File> m_Changed;                  // to be prepared
		float m_Timer = 0.0f;
	};

}
