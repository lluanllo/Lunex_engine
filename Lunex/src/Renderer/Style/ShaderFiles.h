#pragma once

/**
 * @file ShaderFiles.h
 * @brief The shaders of the user (.lushader) that are in use. Each file is read again when it changes on disk; what is
 * wrong in it is told by line, and the last version that worked goes on being used. Get() from any thread,
 * the rest on the main one.
 */

#include "Core/Core.h"
#include "Renderer/Style/ShaderCode.h"

#include <atomic>
#include <filesystem>
#include <memory>
#include <mutex>

namespace Lunex {

	class ShaderFile {
	public:
		struct Checked { std::shared_ptr<const ShaderCode> Code; std::vector<ShaderMessage> Errors; };

		explicit ShaderFile(std::filesystem::path path);

		const std::filesystem::path& Path() const { return m_Path; }
		// The last version that compiles; null when there has been none
		std::shared_ptr<const ShaderCode> Good() const { std::scoped_lock lock(m_Mutex); return m_Good; }
		// As it is on disk, with its errors: for the inspector and the code editor
		std::shared_ptr<const ShaderCode> Last() const { std::scoped_lock lock(m_Mutex); return m_Last; }
		const std::vector<ShaderMessage>& Errors() const { return m_Errors; }
		bool Checking() const { return m_Pending != nullptr; }
		uint32_t Version() const { return m_Version; }   // one more each time that any of this changes

	private:
		friend class ShaderFiles;
		void Look();                      // has the file changed? has its check ended?
		void Take(Checked&& result, bool tell = true);

		struct Pending;
		std::filesystem::path m_Path;
		std::filesystem::file_time_type m_Time{};
		bool m_There = false;
		std::shared_ptr<const ShaderCode> m_Good, m_Last;
		std::vector<ShaderMessage> m_Errors;
		std::shared_ptr<Pending> m_Pending;
		std::atomic<uint32_t> m_Version = 0;
		mutable std::mutex m_Mutex;       // m_Good and m_Last: materials are also loaded on workers
	};

	class ShaderFiles {
	public:
		// The file of a path (relative ones: of the project's assets). Checked before it returns the first time. Null
		// for an empty path
		static Ref<ShaderFile> Get(const std::string& path);
		// Looks at the files, a few times per second at most
		static void Update();
		// Now, for one that has just been written
		static void Update(const std::string& path);
		// A text that is not saved yet, checked: it is drawn with until the file changes or is read again
		static void Show(const std::string& path, ShaderFile::Checked&& unsaved);
		static void Reload(const std::string& path);
		static void Clear();              // another project

		// Reads and compiles a text, as the renderers will. From any thread
		static ShaderFile::Checked Check(const std::string& text);
	};

}
