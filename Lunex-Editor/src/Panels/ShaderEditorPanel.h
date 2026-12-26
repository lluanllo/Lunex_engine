#pragma once

/**
 * @file ShaderEditorPanel.h
 * @brief The code editor of the user's shaders (.lushader): what is written is compiled and seen in the viewport while
 * it is typed, what is wrong is told on its line, and at the side there is everything that a shader can use.
 */

#include "Renderer/Style/ShaderFiles.h"
#include "UI/Controls/CodeEditor.h"

#include <atomic>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <unordered_set>
#include <vector>

namespace Lunex {

	class ShaderEditorPanel {
	public:
		ShaderEditorPanel() { s_Instance = this; }
		~ShaderEditorPanel() { if (s_Instance == this) s_Instance = nullptr; }

		static void Open(const std::filesystem::path& path, int line = 0);
		void SetOnMaterialMade(const std::function<void(const std::filesystem::path&)>& callback) { m_OnMaterialMade = callback; }
		void OnImGuiRender();

	private:
		struct Check { std::atomic<bool> Done{ false }; ShaderFile::Checked Result; };
		struct Document {
			std::filesystem::path Path;
			std::string Text, Saved;
			std::string Shown;                         // the version that is drawn with
			std::filesystem::file_time_type Time{};
			UI::CodeEditor Editor;
			std::vector<UI::CodeMark> Marks;
			std::unordered_set<std::string> Names;     // the values and functions of the user
			ShaderKind Kind = ShaderKind::Lighting;
			std::shared_ptr<Check> Checking;
			double Changed = 0.0;                      // when it was last typed in; 0: it is checked
			bool Open = true;
			bool Dirty() const { return Text != Saved; }
		};

		bool Load(Document& d);
		void Save(Document& d);
		void Work(Document& d);                        // its check, and the file under it
		void DrawToolbar(Document& d);
		void DrawProblems(Document& d);
		void DrawReference(Document& d, float width);

		std::vector<std::unique_ptr<Document>> m_Documents;
		Document* m_Current = nullptr;
		Document* m_Select = nullptr;                  // the tab to bring to the front
		int m_Focus = 0;
		bool m_Live = true, m_Reference = true;
		std::function<void(const std::filesystem::path&)> m_OnMaterialMade;
		char m_Search[64] = {};
		static inline ShaderEditorPanel* s_Instance = nullptr;
	};

}
