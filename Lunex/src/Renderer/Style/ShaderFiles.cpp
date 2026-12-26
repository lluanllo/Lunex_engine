#include "stpch.h"
#include "ShaderFiles.h"

#include "Core/JobSystem/JobSystem.h"
#include "Log/Log.h"
#include "Project/Project.h"
#include "Renderer/Style/StyleSource.h"

#include <atomic>
#include <chrono>
#include <fstream>
#include <sstream>

namespace Lunex {

	namespace {
		std::unordered_map<std::string, Ref<ShaderFile>> s_Files;   // by where they are
		std::unordered_map<std::string, Ref<ShaderFile>> s_Asked;   // the same, by the path they are asked for with
		std::mutex s_Mutex;                                         // of both
		std::chrono::steady_clock::time_point s_Looked;

		std::string TextOf(const std::filesystem::path& path) {
			std::ifstream in(path, std::ios::binary);
			std::ostringstream out;
			out << in.rdbuf();
			std::string text = out.str();
			if (text.rfind("\xEF\xBB\xBF", 0) == 0) text.erase(0, 3);
			return text;
		}

		std::string KeyOf(const std::string& path) { return Project::ResolveAssetPath(path).lexically_normal().generic_string(); }
	}

	struct ShaderFile::Pending { std::atomic<bool> Done{ false }; Checked Result; };

	ShaderFile::ShaderFile(std::filesystem::path path) : m_Path(std::move(path)) {
		std::error_code ec;
		m_Time = std::filesystem::last_write_time(m_Path, ec);
		m_There = !ec;
		if (m_There) Take(ShaderFiles::Check(TextOf(m_Path)));
		else Take({ nullptr, { { 0, "The file is not there" } } });
	}

	void ShaderFile::Take(Checked&& result, bool tell) {
		m_Errors = std::move(result.Errors);
		if (result.Code) {
			std::scoped_lock lock(m_Mutex);
			m_Last = std::move(result.Code);
			if (m_Errors.empty()) m_Good = m_Last;
		}
		m_Version++;
		if (tell) for (const ShaderMessage& e : m_Errors) LNX_LOG_WARN("{0}({1}): {2}", m_Path.filename().string(), e.Line, e.Text);
	}

	void ShaderFile::Look() {
		if (m_Pending) {
			if (!m_Pending->Done.load(std::memory_order_acquire)) return;
			Take(std::move(m_Pending->Result));
			m_Pending.reset();
		}
		std::error_code ec;
		const auto time = std::filesystem::last_write_time(m_Path, ec);
		if (ec) {   // (an editor that writes it anew takes it away for a moment: what there was stays)
			if (m_There) { m_There = false; Take({ nullptr, { { 0, "The file is not there" } } }); }
			return;
		}
		if (m_There && time == m_Time) return;
		m_There = true;
		m_Time = time;
		m_Pending = std::make_shared<Pending>();
		const auto check = [pending = m_Pending, path = m_Path]() {
			pending->Result = ShaderFiles::Check(TextOf(path));
			pending->Done.store(true, std::memory_order_release);
		};
		if (JobSystem::IsInitialized()) JobSystem::Get().ScheduleIO(check);
		else check();
	}

	ShaderFile::Checked ShaderFiles::Check(const std::string& text) {
		ShaderFile::Checked out;
		auto code = std::make_shared<ShaderCode>(ShaderCode::Read(text));
		out.Errors = code->Valid() ? StyleSource::Compile(*code) : code->Errors;
		out.Code = std::move(code);
		return out;
	}

	Ref<ShaderFile> ShaderFiles::Get(const std::string& path) {
		if (path.empty()) return nullptr;
		std::scoped_lock lock(s_Mutex);
		// (the same path is another file in another project)
		static std::filesystem::path s_Project;
		if (std::filesystem::path assets = Project::GetActive() ? Project::GetActiveAssetDirectory() : std::filesystem::path(); assets != s_Project) {
			s_Project = std::move(assets);
			s_Asked.clear();
		}
		if (const auto it = s_Asked.find(path); it != s_Asked.end()) return it->second;
		const std::string key = KeyOf(path);
		Ref<ShaderFile>& file = s_Files[key];
		if (!file) file = CreateRef<ShaderFile>(std::filesystem::path(key));
		return s_Asked[path] = file;
	}

	void ShaderFiles::Update() {
		const auto now = std::chrono::steady_clock::now();
		if (now - s_Looked < std::chrono::milliseconds(300)) return;
		s_Looked = now;
		std::scoped_lock lock(s_Mutex);
		for (auto& [key, file] : s_Files) file->Look();
	}

	void ShaderFiles::Update(const std::string& path) {
		std::scoped_lock lock(s_Mutex);
		if (const auto it = s_Files.find(KeyOf(path)); it != s_Files.end()) it->second->Look();
	}

	void ShaderFiles::Show(const std::string& path, ShaderFile::Checked&& unsaved) {
		std::scoped_lock lock(s_Mutex);
		if (const auto it = s_Files.find(KeyOf(path)); it != s_Files.end()) it->second->Take(std::move(unsaved), false);
	}

	void ShaderFiles::Reload(const std::string& path) {
		std::scoped_lock lock(s_Mutex);
		if (const auto it = s_Files.find(KeyOf(path)); it != s_Files.end()) {
			it->second->m_Time = {};
			it->second->Look();
		}
	}

	void ShaderFiles::Clear() {
		std::scoped_lock lock(s_Mutex);
		s_Files.clear();
		s_Asked.clear();
	}

}
