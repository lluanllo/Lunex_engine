#pragma once

/**
 * @file NatureLibrary.h
 * @brief The presets as pictures: search, categories and a grid of cards. NatureThumbs makes the pictures, one at a time, and
 * keeps them in the cache of the engine.
 */

#include "Core/Core.h"
#include "Nature/Grown.h"
#include "Nature/Presets.h"
#include "Renderer/Texture.h"

#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace Lunex {

	class MaterialPreviewRenderer;

	class NatureThumbs {
	public:
		NatureThumbs();
		~NatureThumbs();

		// Null while it is not ready. `make` is asked once
		Ref<Texture2D> Get(const std::string& key, const std::function<Nature::Recipe()>& make);

	private:
		struct Entry {
			Ref<Texture2D> Picture;
			Nature::Recipe Of;
			std::filesystem::path Marker;   // the file the cache of pictures knows it by
		};
		void Step();                        // once a frame: the one that is being made

		Scope<MaterialPreviewRenderer> m_Painter;
		std::unordered_map<std::string, Entry> m_Entries;
		std::vector<std::string> m_Waiting;
		std::shared_ptr<Nature::Growing> m_Job;
		std::string m_Making;
		int m_Frame = -1;
		bool m_Looked = false;              // one from disk in this frame
	};

	class NatureLibrary {
	public:
		// A click loads one; the menu of a card also adds its parts to what there is
		void Draw(const std::function<void(const Nature::Preset&)>& load, const std::function<void(const Nature::Preset&)>& add);

	private:
		NatureThumbs m_Thumbs;
		char m_Search[64] = {};
		std::string m_Category;             // "" = all
	};

}
