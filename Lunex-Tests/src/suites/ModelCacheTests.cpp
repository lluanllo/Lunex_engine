// ModelCache: what is read is what was written, a damaged or cut entry is never trusted, and a
// changed source file (or the .bin / .mtl it reads) is imported again
#include "../Suite.h"
#include "stpch.h"
#include "Resources/Mesh/ModelFiles.h"
#include "Resources/Mesh/ModelSummary.h"
#include "Resources/Mesh/ModelCache.h"
#include "Resources/Mesh/TextureReference.h"

#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>

namespace Suite_ModelCache {

	namespace fs = std::filesystem;
	using namespace Lunex;
	int g_Pass = 0, g_Fail = 0;

	void Check(bool ok, const char* what) {
		if (ok) { g_Pass++; return; }
		g_Fail++;
		printf("FAIL %s\n", what);
	}

	void Put(const fs::path& path, const std::string& text) {
		fs::create_directories(path.parent_path());
		std::ofstream(path, std::ios::binary) << text;
	}

	std::string Get(const fs::path& path) {
		std::ifstream file(path, std::ios::binary);
		return std::string(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
	}

	template<typename T> bool SameBytes(const std::vector<T>& a, const std::vector<T>& b) {
		return a.size() == b.size() && (a.empty() || std::memcmp(a.data(), b.data(), a.size() * sizeof(T)) == 0);
	}

	bool Same(const ModelTexture& a, const ModelTexture& b) {
		return a.Path == b.Path && a.UVSet == b.UVSet && a.Offset == b.Offset && a.Scale == b.Scale && a.Rotation == b.Rotation
			&& a.Closest == b.Closest && a.WrapU == b.WrapU && a.WrapV == b.WrapV;
	}

	bool Same(const ModelData& a, const ModelData& b) {
		if (a.Meshes.size() != b.Meshes.size() || a.Materials.size() != b.Materials.size() || a.Maps.size() != b.Maps.size()
			|| a.Images.size() != b.Images.size() || a.Embedded != b.Embedded || (a.Rig != nullptr) != (b.Rig != nullptr)
			|| a.Animations.size() != b.Animations.size() || a.Lights.size() != b.Lights.size()) return false;
		for (size_t i = 0; i < a.Meshes.size(); i++) {
			const ModelMeshData& m = a.Meshes[i];
			const ModelMeshData& n = b.Meshes[i];
			if (m.Material != n.Material || !SameBytes(m.Vertices, n.Vertices) || !SameBytes(m.Indices, n.Indices)
				|| !SameBytes(m.BoneIDs, n.BoneIDs) || !SameBytes(m.BoneIDs2, n.BoneIDs2) || !SameBytes(m.BoneWeights, n.BoneWeights)
				|| !SameBytes(m.BoneWeights2, n.BoneWeights2) || m.MorphTargets.size() != n.MorphTargets.size()) return false;
			for (size_t t = 0; t < m.MorphTargets.size(); t++) {
				const MorphTarget& x = m.MorphTargets[t];
				const MorphTarget& y = n.MorphTargets[t];
				if (x.Name != y.Name || x.DefaultWeight != y.DefaultWeight || !SameBytes(x.Vertices, y.Vertices)
					|| !SameBytes(x.PositionDeltas, y.PositionDeltas) || !SameBytes(x.NormalDeltas, y.NormalDeltas)) return false;
			}
		}
		for (size_t i = 0; i < a.Materials.size(); i++) {
			const ModelMaterialData& m = a.Materials[i];
			const ModelMaterialData& n = b.Materials[i];
			if (m.Name != n.Name || m.BaseColor != n.BaseColor || !Same(m.BaseColorTexture, n.BaseColorTexture) || m.Metallic != n.Metallic
				|| m.Roughness != n.Roughness || m.AlphaMode != n.AlphaMode || m.DoubleSided != n.DoubleSided || m.VertexColors != n.VertexColors
				|| !Same(m.AnisotropyTexture, n.AnisotropyTexture) || m.AnisotropyRotation != n.AnisotropyRotation || m.IOR != n.IOR) return false;
			if (a.Maps[i].size() != b.Maps[i].size()) return false;
			for (size_t u = 0; u < a.Maps[i].size(); u++) {
				const ModelMapUse& x = a.Maps[i][u];
				const ModelMapUse& y = b.Maps[i][u];
				if (x.Slot != y.Slot || x.Choice != y.Choice || x.Color != y.Color || x.Reference != y.Reference) return false;
			}
		}
		for (size_t i = 0; i < a.Images.size(); i++)
			if (a.Images[i].Reference != b.Images[i].Reference || a.Images[i].Color != b.Images[i].Color) return false;
		if (a.Rig) {
			if (!SameBytes(a.Rig->BoneOffsets, b.Rig->BoneOffsets) || a.Rig->BoneIndexByName != b.Rig->BoneIndexByName
				|| a.Rig->NodeIndexByName != b.Rig->NodeIndexByName || a.Rig->GlobalInverse != b.Rig->GlobalInverse
				|| a.Rig->Nodes.size() != b.Rig->Nodes.size()) return false;
			for (size_t i = 0; i < a.Rig->Nodes.size(); i++) {
				const SkeletonNode& x = a.Rig->Nodes[i];
				const SkeletonNode& y = b.Rig->Nodes[i];
				if (x.Name != y.Name || x.Parent != y.Parent || x.BoneIndex != y.BoneIndex || x.LocalBindTransform != y.LocalBindTransform) return false;
			}
		}
		for (size_t i = 0; i < a.Animations.size(); i++) {
			const AnimationClip& x = *a.Animations[i];
			const AnimationClip& y = *b.Animations[i];
			if (x.Name != y.Name || x.DurationTicks != y.DurationTicks || x.TicksPerSecond != y.TicksPerSecond
				|| x.Channels.size() != y.Channels.size() || x.Morphs.size() != y.Morphs.size()) return false;
			for (size_t c = 0; c < x.Channels.size(); c++)
				if (x.Channels[c].NodeIndex != y.Channels[c].NodeIndex || !SameBytes(x.Channels[c].Positions, y.Channels[c].Positions)
					|| !SameBytes(x.Channels[c].Rotations, y.Channels[c].Rotations) || !SameBytes(x.Channels[c].Scales, y.Channels[c].Scales)) return false;
			for (size_t c = 0; c < x.Morphs.size(); c++)
				if (x.Morphs[c].Key != y.Morphs[c].Key || !SameBytes(x.Morphs[c].Values, y.Morphs[c].Values)) return false;
		}
		for (size_t i = 0; i < a.Lights.size(); i++) {
			const ModelLight& x = a.Lights[i];
			const ModelLight& y = b.Lights[i];
			if (x.Name != y.Name || x.Type != y.Type || x.Color != y.Color || x.Intensity != y.Intensity || x.OuterConeDegrees != y.OuterConeDegrees
				|| x.InnerConeDegrees != y.InnerConeDegrees || x.Position != y.Position || x.Direction != y.Direction) return false;
		}
		return true;
	}

	ModelData Static() {
		ModelData d;
		ModelMeshData mesh;
		for (int i = 0; i < 3; i++) {
			Vertex v{};
			v.Position = { float(i), 0.5f * i, -1.0f };
			v.Normal = { 0.0f, 1.0f, 0.0f };
			v.Color = { 0.25f, 0.5f, 0.75f, 1.0f };
			mesh.Vertices.push_back(v);
		}
		mesh.Indices = { 0, 1, 2 };
		d.Meshes.push_back(mesh);
		ModelMaterialData m;
		m.Name = "brick";
		m.BaseColor = { 0.1f, 0.2f, 0.3f, 0.4f };
		m.BaseColorTexture.Path = "textures\\brick.png";
		m.BaseColorTexture.Scale = { 2.0f, 3.0f };
		m.BaseColorTexture.WrapV = ModelTexture::Wrap::Mirror;
		m.AlphaMode = ModelAlphaMode::Blend;
		m.DoubleSided = true;
		m.AnisotropyRotation = 0.7f;
		m.AnisotropyTexture.Path = "*0";
		d.Materials.push_back(m);
		d.Maps.push_back({ { 0, 1, true, "textures\\brick.png" }, { 5, 0, true, "*0" } });
		d.Images = { { "textures\\brick.png", true }, { "*0", false } };
		ModelLight light;
		light.Name = "lamp";
		light.Type = ModelLight::Kind::Spot;
		light.Intensity = 12.0f;
		light.Position = { 1.0f, 2.0f, 3.0f };
		d.Lights.push_back(light);
		return d;
	}

	ModelData Skinned() {
		ModelData d = Static();
		ModelMeshData& mesh = d.Meshes[0];
		mesh.BoneIDs.assign(3, glm::ivec4(0, 1, 0, 0));
		mesh.BoneIDs2.assign(3, glm::ivec4(0));
		mesh.BoneWeights.assign(3, glm::vec4(0.75f, 0.25f, 0.0f, 0.0f));
		mesh.BoneWeights2.assign(3, glm::vec4(0.0f));
		MorphTarget smile;
		smile.Name = "Smile";
		smile.DefaultWeight = 0.5f;
		smile.Vertices = { 2 };
		smile.PositionDeltas = { { 0.0f, 0.1f, 0.0f } };
		smile.NormalDeltas = { { 0.0f, 0.0f, 0.1f } };
		mesh.MorphTargets.push_back(smile);
		d.Rig = CreateRef<Skeleton>();
		d.Rig->BoneOffsets = { glm::mat4(1.0f), glm::mat4(2.0f) };
		d.Rig->BoneIndexByName = { { "hip", 0 }, { "spine", 1 } };
		d.Rig->Nodes.resize(3);
		d.Rig->Nodes[0].Name = "root";
		d.Rig->Nodes[1] = { "hip", 0, glm::mat4(3.0f), 0 };
		d.Rig->Nodes[2] = { "spine", 1, glm::mat4(4.0f), 1 };
		d.Rig->NodeIndexByName = { { "root", 0 }, { "hip", 1 }, { "spine", 2 } };
		auto clip = CreateRef<AnimationClip>();
		clip->Name = "walk";
		clip->DurationTicks = 30.0f;
		clip->TicksPerSecond = 30.0f;
		AnimationChannel channel;
		channel.NodeIndex = 2;
		channel.Positions = { { 0.0f, glm::vec3(1.0f) }, { 30.0f, glm::vec3(2.0f) } };
		channel.Rotations = { { 0.0f, glm::quat(1.0f, 0.0f, 0.0f, 0.0f) } };
		channel.Scales = { { 0.0f, glm::vec3(1.0f) } };
		clip->Channels.push_back(channel);
		clip->Morphs.push_back({ "Smile", { { 0.0f, 0.0f }, { 30.0f, 1.0f } } });
		d.Animations.push_back(clip);
		return d;
	}

	struct Project {
		fs::path Root, Cache, Source;
		ModelImportOptions Options;
		explicit Project(const char* name, const char* file = "model.fbx") : Root(fs::absolute(name)) {
			Cache = Root / "Cache" / "Models";
			Source = Root / "Assets" / file;
			Put(Source, "the model");
		}
		void Write(const ModelData& d) const { ModelCache::Write(Cache, Root, Source, Options, 1, ModelCache::Stamp(Source), d); }
		bool Read(ModelData& d) const { return ModelCache::Read(Cache, Root, Source, Options, 1, d); }
		bool Hit() const { ModelData d; return Read(d); }
		fs::path Entry() const {
			for (const auto& e : fs::directory_iterator(Cache)) return e.path();
			return {};
		}
	};

	void RoundTrip() {
		for (const bool skinned : { false, true }) {
			Project p(skinned ? "skinned" : "static");
			const ModelData written = skinned ? Skinned() : Static();
			Check(!p.Hit(), "empty cache misses");
			p.Write(written);
			ModelData read;
			Check(p.Read(read), "entry is read");
			Check(Same(written, read), skinned ? "skinned model comes back equal" : "static model comes back equal");
		}
	}

	// The checksum as the cache computes it, to reach the checks behind it
	uint64_t Hash(const char* data, size_t size) {
		uint64_t hash = 1469598103934665603ull;
		size_t i = 0;
		for (; i + 8 <= size; i += 8) {
			uint64_t word;
			std::memcpy(&word, data + i, 8);
			hash = (hash ^ word) * 1099511628211ull;
			hash ^= hash >> 32;
		}
		for (; i < size; ++i) hash = (hash ^ static_cast<unsigned char>(data[i])) * 1099511628211ull;
		return hash;
	}

	void Damage() {
		Project p("damaged");
		p.Write(Skinned());
		const fs::path entry = p.Entry();
		const std::string good = Get(entry);
		constexpr size_t kHeader = 32, kChecksum = 24;

		bool rejected = true;
		for (size_t length = 0; length < good.size(); length += 37) { Put(entry, good.substr(0, length)); rejected &= !p.Hit(); }
		Check(rejected, "truncated entries are rejected");
		rejected = true;
		for (size_t at = 0; at < good.size(); at += 29) {
			if (at >= 12 && at < 16) continue;   // unused header field
			std::string bad = good;
			bad[at] = static_cast<char>(bad[at] ^ 0x5A);
			Put(entry, bad);
			rejected &= !p.Hit();
		}
		Check(rejected, "flipped bytes are rejected");
		Put(entry, good + "tail");
		Check(!p.Hit(), "an entry with more than it says is rejected");

		// Huge counts behind a right checksum: refused without allocating them, no crash
		for (size_t at = kHeader; at + 8 <= good.size(); at += 17) {
			std::string bad = good;
			const uint64_t huge = 0x7FFFFFFFFFFFull;
			std::memcpy(&bad[at], &huge, 8);
			const uint64_t sum = Hash(bad.data() + kHeader, bad.size() - kHeader);
			std::memcpy(&bad[kChecksum], &sum, 8);
			Put(entry, bad);
			p.Hit();
		}
		Put(entry, good);
		Check(p.Hit(), "the good entry still reads");

		ModelData broken = Static();
		broken.Meshes[0].Indices = { 0, 1, 3 };
		p.Write(broken);
		Check(!p.Hit(), "an index past the vertices is rejected");
		p.Write(Static());
		Check(p.Hit(), "and the entry is written again over it");
	}

	void Invalidation() {
		{
			Project p("changed");
			p.Write(Static());
			Put(p.Source, "the model, edited");
			Check(!p.Hit(), "a source of another size misses");
			p.Write(Static());
			fs::last_write_time(p.Source, fs::last_write_time(p.Source) + std::chrono::seconds(5));
			Check(!p.Hit(), "a source written again misses");
			p.Write(Static());
			ModelData d;
			Check(!ModelCache::Read(p.Cache, p.Root, p.Source, p.Options, 2, d), "another importer version misses");
			p.Options.FlipUVs = true;
			Check(!p.Hit(), "other options miss");
		}
		{
			Project p("gltf", "scene.gltf");
			Put(p.Source, "{\"buffers\":[{\"uri\":\"the%20data.bin\",\"byteLength\":4}]}");
			Put(p.Source.parent_path() / "the data.bin", "1234");
			p.Write(Static());
			Check(p.Hit(), "gltf entry is read");
			Put(p.Source.parent_path() / "the data.bin", "12345");
			Check(!p.Hit(), "a changed .bin misses");
		}
		{
			Project p("obj", "box.obj");
			Put(p.Source, "mtllib box.mtl\r\nv 0 0 0\r\n");
			p.Write(Static());
			Check(p.Hit(), "obj entry without its .mtl is read");
			Put(p.Source.parent_path() / "box.mtl", "newmtl a");
			Check(!p.Hit(), "a .mtl that appears misses");
		}
		{
			Project p("embedded");
			ModelData d = Static();
			d.Embedded["*0"] = "model.textures/image_0.png";
			Put(p.Root / "Assets" / "model.textures" / "image_0.png", "png");
			p.Write(d);
			Check(p.Hit(), "embedded entry is read");
			fs::remove(p.Root / "Assets" / "model.textures" / "image_0.png");
			Check(!p.Hit(), "a deleted embedded texture imports again");
		}
		{
			Project p("before");
			p.Write(Static());
			const fs::path moved = fs::absolute("after");
			fs::rename(p.Root, moved);
			ModelData d;
			Check(ModelCache::Read(moved / "Cache" / "Models", moved, moved / "Assets" / "model.fbx", p.Options, 1, d), "a moved project keeps its entries");
		}
	}

	// ModelFiles::Copy takes the model whole, wherever its images are, and writes over nothing
	void CopyFiles() {
		std::error_code ec;
		fs::remove_all("copy", ec);
		const fs::path source = fs::absolute("copy/pack/model/quad.obj");
		Put(source, "mtllib quad.mtl\nv 0 0 0\nv 1 0 0\nv 1 1 0\nusemtl paint\nf 1 2 3\n");
		Put(source.parent_path() / "quad.mtl", "newmtl paint\nmap_Kd C:\\author\\paint.png\n");
		Put("copy/pack/textures/paint.png", "image");
		ModelSummary summary;
		summary.Images.push_back({ "C:\\author\\paint.png", false, true });
		Check(!TextureReference::Find(source.parent_path().generic_string(), summary.Images[0].Reference).empty(), "an image in ../textures is found");

		std::string error;
		const fs::path folder = fs::absolute("copy/project/quad");
		const fs::path first = ModelFiles::Copy(source, summary, folder, error);
		Check(first == folder / "quad.obj" && error.empty(), "the model is copied");
		Check(fs::exists(folder / "quad.mtl") && fs::exists(folder / "paint.png"), "with its materials and images, inside the folder");
		Check(!TextureReference::Find(folder.generic_string(), summary.Images[0].Reference).empty(), "and the copy finds its images");
		Check(ModelFiles::Copy(source, summary, folder, error) == first, "the same model again uses the copy");
		Put(source, "v 0 0 0\nv 2 0 0\nv 2 2 0\nv 0 2 0\nf 1 2 3 4\n");
		const std::string before = Get(first);
		Check(ModelFiles::Copy(source, summary, folder, error) == fs::absolute("copy/project/quad_2/quad.obj"), "another one of the same name goes to its own folder");
		Check(Get(first) == before, "and the first is as it was");
	}

	int RunSuite() {
		g_Pass = g_Fail = 0;
		RoundTrip();
		Damage();
		Invalidation();
		CopyFiles();
		printf("%d passed, %d failed\n", g_Pass, g_Fail);
		return g_Fail;
	}

	static LunexTests::Registrar s_Registrar("ModelCache", RunSuite);
}
