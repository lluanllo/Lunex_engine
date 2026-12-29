#include "stpch.h"
#include "SceneLoader.h"

#include "Scene/Scene.h"
#include "Scene/Systems/SceneRenderSystem.h"
#include "Scene/Serialization/SceneReader.h"
#include "Assets/Mesh/MeshAsset.h"
#include "Core/JobSystem/JobSystem.h"
#include "Project/Project.h"

#include <chrono>
#include <map>

namespace Lunex {

	using Clock = std::chrono::steady_clock;

	void LoadedScene::ApplySettings() const { if (Reader) Reader->ApplySettings(); }

	struct SceneLoader::Load {
		// The assets of one source file: they are read one after another (the same cache entry, the same extracted images)
		struct Source {
			std::vector<Ref<MeshAsset>> Assets;
			Ref<std::vector<Ref<ModelData>>> Data = CreateRef<std::vector<Ref<ModelData>>>();   // the worker's, until the counter says so
			Ref<JobCounter> Pending;
		};

		std::filesystem::path File;
		std::filesystem::file_time_type Written;
		Stage At = Stage::Reading;
		Ref<SceneReader> Reader;
		Ref<Scene> World;
		Ref<JobCounter> Parsing;
		Ref<bool> Parsed = CreateRef<bool>(false);
		size_t NextFile = 0;                       // of the models of the reader
		std::map<std::string, Source> BySource;
		std::vector<Source> Sources;
		size_t NextSource = 0;
		uint32_t Kept = 0;                     // updates since its entities are there

		// For the log
		Clock::time_point Began = Clock::now();
		double WorkMs = 0.0, LongestMs = 0.0;
		std::string Longest;
		uint32_t Frames = 0;
	};

	namespace {
		// Its text is a big tree of small pieces: a worker takes it apart
		Ref<SceneReader> MakeReader(const std::filesystem::path& file) {
			return Ref<SceneReader>(new SceneReader(file), [](SceneReader* reader) {
				if (JobSystem::IsInitialized()) JobSystem::Get().ScheduleIO([reader] { delete reader; });
				else delete reader;
			});
		}

		std::string KeyOf(const std::filesystem::path& file) {
			std::error_code error;
			std::string key = std::filesystem::absolute(file, error).lexically_normal().generic_string();
			std::transform(key.begin(), key.end(), key.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
			return key;
		}
	}

	SceneLoader& SceneLoader::Get() {
		static SceneLoader& loader = *new SceneLoader();   // leaked: it may hold GPU resources after the statics
		return loader;
	}

	std::filesystem::path SceneLoader::Resolve(const std::string& path) {
		std::filesystem::path file = path;
		if (file.is_relative()) file = (Project::GetActive() ? Project::GetActiveAssetDirectory() : std::filesystem::path("assets")) / file;
		return file;
	}

	void SceneLoader::Request(const std::string& path) {
		m_Requested = path;
		m_HasRequest = true;
	}

	float SceneLoader::GetProgress() const {
		if (m_HasRequest) return m_Requested.empty() ? -1.0f : 0.0f;
		if (!m_Load) return -1.0f;
		const Load& load = *m_Load;
		switch (load.At) {
			case Stage::Reading:  return 0.0f;
			case Stage::Files:    return 0.05f;
			case Stage::Models:   return 0.1f + 0.5f * static_cast<float>(load.NextSource) / static_cast<float>(std::max<size_t>(load.Sources.size(), 1));
			case Stage::Entities: return 0.6f + 0.3f * load.Reader->GetProgress();
			case Stage::Systems:  return 0.9f;
			case Stage::Ready:    return 1.0f;
			case Stage::Failed:   break;
		}
		return -1.0f;
	}

	bool SceneLoader::Exists(const std::string& path) const {
		std::error_code error;
		return !path.empty() && std::filesystem::is_regular_file(Resolve(path), error);
	}

	bool SceneLoader::IsReady(const std::string& path) const {
		if (path.empty() || m_HasRequest || !m_Load || m_Load->At != Stage::Ready) return false;
		const std::filesystem::path file = Resolve(path);
		std::error_code error;
		return KeyOf(m_Load->File) == KeyOf(file) && m_Load->Written == std::filesystem::last_write_time(file, error) && !error;
	}

	SceneLoader::Status SceneLoader::GetStatus() const {
		Status status;
		status.Progress = GetProgress();
		if (status.Progress < 0.0f) return status;
		status.What = "Reading the scene";
		if (m_HasRequest || !m_Load) return status;
		const Load& load = *m_Load;
		const auto count = [](size_t done, size_t of) { return std::to_string(std::min(done, of)) + " of " + std::to_string(of); };
		switch (load.At) {
			case Stage::Files:
				status.What = "Finding the models";
				status.Detail = count(load.NextFile, load.Reader->GetModels().size());
				break;
			case Stage::Models:
				status.What = "Loading models";
				if (load.NextSource < load.Sources.size()) {
					status.Detail = count(load.NextSource + 1, load.Sources.size());
					if (const auto& assets = load.Sources[load.NextSource].Assets; !assets.empty()) status.Detail += "  " + assets.front()->GetSourcePath().filename().string();
				}
				break;
			case Stage::Entities:
				status.What = "Creating entities";
				status.Detail = std::to_string(static_cast<int>(load.Reader->GetProgress() * 100.0f)) + " %";
				break;
			case Stage::Systems:
			case Stage::Ready: status.What = "Preparing the game"; break;
			default: status.Detail = load.File.filename().string(); break;
		}
		return status;
	}

	void SceneLoader::Begin(const std::filesystem::path& file) {
		if (m_Load && m_Load->At != Stage::Failed && KeyOf(m_Load->File) == KeyOf(file)) return;
		m_Load = CreateRef<Load>();
		Load& load = *m_Load;
		load.File = file;
		std::error_code error;
		load.Written = std::filesystem::last_write_time(file, error);
		if (error) {
			LNX_LOG_ERROR("PreloadScene: scene not found: {0}", file.string());
			load.At = Stage::Failed;
			return;
		}
		load.Reader = MakeReader(file);
		load.Parsing = JobSystem::Get().CreateCounter(1);
		JobSystem::Get().ScheduleIO([reader = load.Reader, parsed = load.Parsed] { *parsed = reader->Parse(); }, load.Parsing);
	}

	bool SceneLoader::Step() {
		Load& load = *m_Load;
		JobSystem& jobs = JobSystem::Get();
		const auto start = Clock::now();
		std::string what;
		switch (load.At) {
			case Stage::Reading: {
				if (!jobs.Poll(load.Parsing)) return false;
				if (!*load.Parsed) { load.At = Stage::Failed; return false; }
				load.Reader->Prepare();
				load.World = CreateRef<Scene>();
				load.At = Stage::Files;
				what = "preparing";
				break;
			}
			case Stage::Files: {
				what = "mesh assets";
				if (load.NextFile < load.Reader->GetModels().size()) {
					const auto& path = load.Reader->GetModels()[load.NextFile++];
					std::error_code error;
					if (!std::filesystem::exists(path, error)) break;   // said when the entity asks for it
					Ref<MeshAsset> asset = MeshAsset::LoadShared(path);
					if (asset) load.BySource[asset->GetSourcePath().lexically_normal().generic_string()].Assets.push_back(std::move(asset));
					break;
				}
				for (auto& [file, source] : load.BySource) load.Sources.push_back(std::move(source));
				load.BySource.clear();
				for (Load::Source& source : load.Sources) {
					std::vector<std::function<Ref<ModelData>()>> readers;
					for (const auto& asset : source.Assets) readers.push_back(asset->ReadAhead());
					source.Pending = jobs.CreateCounter(1);
					// (nothing of the load itself: it may be cancelled meanwhile, and its models die on the main thread)
					jobs.ScheduleIO([data = source.Data, readers = std::move(readers)] {
						for (const auto& read : readers) data->push_back(read ? read() : nullptr);
					}, source.Pending);
				}
				load.At = Stage::Models;
				break;
			}
			case Stage::Models: {
				if (load.NextSource == load.Sources.size()) { load.At = Stage::Entities; return true; }
				Load::Source& source = load.Sources[load.NextSource];
				if (!jobs.Poll(source.Pending)) return false;
				for (size_t i = 0; i < source.Assets.size(); i++) {
					if (i < source.Data->size()) source.Assets[i]->Accept(std::move((*source.Data)[i]));
					source.Assets[i]->GetModel();   // to the GPU
				}
				if (!source.Assets.empty()) what = source.Assets.front()->GetSourcePath().filename().string();
				source.Data = nullptr;
				load.NextSource++;
				break;
			}
			case Stage::Entities:
				what = "entities";
				if (load.Reader->ReadSome(load.World, start)) {
					load.At = Stage::Systems;
				}
				break;
			case Stage::Systems:
				what = "systems";
				if (const PreloadStep step = load.World->PreloadSystems(&what); step == PreloadStep::Waiting) return false;
				else if (step == PreloadStep::Done) {
					load.At = Stage::Ready;
					LNX_LOG_INFO("Scene '{0}' ready in {1:.1f} s: {2:.0f} ms of the main thread in {3} frames, the longest step {4:.1f} ms ({5})",
						load.File.filename().string(), std::chrono::duration<double>(Clock::now() - load.Began).count(), load.WorkMs, load.Frames, load.LongestMs, load.Longest);
				}
				break;
			case Stage::Ready:
			case Stage::Failed:
				return false;
		}
		const double ms = std::chrono::duration<double, std::milli>(Clock::now() - start).count();
		load.WorkMs += ms;
		if (ms > load.LongestMs) { load.LongestMs = ms; load.Longest = what; }
		return true;
	}

	void SceneLoader::LetGo(Ref<Scene> scene) { m_Leaving = std::move(scene); }

	void SceneLoader::Update(float milliseconds) {
		const auto until = Clock::now() + std::chrono::duration_cast<Clock::duration>(std::chrono::duration<float, std::milli>(milliseconds));
		if (m_Leaving) {
			if (m_Leaving->DestroySome(until)) m_Leaving = nullptr;
			return;
		}
		if (m_HasRequest) {
			m_HasRequest = false;
			if (m_Requested.empty()) m_Load = nullptr;
			else Begin(Resolve(m_Requested));
		}
		if (!m_Load || m_Load->At == Stage::Failed) return;
		if (m_Load->At == Stage::Ready) {
			KeepMeshes();
			return;
		}
		if (m_Load->At == Stage::Systems) KeepMeshes();
		m_Load->Frames++;
		while (Clock::now() < until && Step()) {}
	}

	// The renderer lets go of the meshes nobody draws for some seconds
	void SceneLoader::KeepMeshes() {
		if (++m_Load->Kept % 64 == 0) SceneRenderSystem::KeepPreloaded(*m_Load->World);
	}

	LoadedScene SceneLoader::Take(const std::string& path) {
		const std::filesystem::path file = Resolve(path);
		std::error_code error;
		const auto written = std::filesystem::last_write_time(file, error);
		if (path.empty() || error) return {};

		m_HasRequest = false;   // asked for and changed to in one frame: there is nothing to gain
		const Ref<Load> load = m_Load && KeyOf(m_Load->File) == KeyOf(file) && m_Load->Written == written ? m_Load : nullptr;
		if (load && load->At != Stage::Failed) {
			JobSystem& jobs = JobSystem::Get();
			// (what its systems did not get to do ahead, they do as always)
			while (load->At == Stage::Reading || load->At == Stage::Files || load->At == Stage::Models || load->At == Stage::Entities) {
				if (Step()) continue;
				if (load->At == Stage::Reading) jobs.Wait(load->Parsing);
				else if (load->At == Stage::Models && load->NextSource < load->Sources.size()) jobs.Wait(load->Sources[load->NextSource].Pending);
			}
			m_Load = nullptr;
			if (load->At != Stage::Failed) return { load->World, load->Reader };
			return {};
		}
		m_Load = nullptr;

		LoadedScene loaded{ nullptr, MakeReader(file) };
		if (!loaded.Reader->Parse()) return {};
		loaded.World = CreateRef<Scene>();
		loaded.Reader->ReadAll(loaded.World);
		return loaded;
	}

	void SceneLoader::Cancel() {
		m_Leaving = nullptr;
		m_Load = nullptr;
		m_HasRequest = false;
	}

}
