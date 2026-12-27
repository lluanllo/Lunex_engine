#include "stpch.h"
#include "ModelCache.h"

#include <yaml-cpp/yaml.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <functional>
#include <thread>
#include <type_traits>

namespace Lunex::ModelCache {

	namespace {

		constexpr uint32_t kMagic = 0x444D584C;   // "LXMD"
		constexpr uint32_t kVersion = 2;          // bump when the format or what the import makes changes

		static_assert(sizeof(Vertex) == 84, "Vertex changed: it is stored as it is, bump kVersion");

		struct Header {
			uint32_t Magic = kMagic;
			uint32_t Version = kVersion;
			uint32_t Importer = 0;
			uint32_t Reserved = 0;
			uint64_t Size = 0;       // of what follows
			uint64_t Checksum = 0;   // of what follows
		};

		uint64_t Hash(const char* data, size_t size) {   // FNV-1a over 8 bytes at a time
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

		// One description of the format for both ways: what is written is what is read
		struct Archive {
			std::string Buffer;        // writing
			const char* At = nullptr;  // reading
			size_t Left = 0;
			bool Reading = false;
			bool Ok = true;

			void Raw(void* data, size_t size) {
				if (size == 0) return;
				if (!Reading) { Buffer.append(static_cast<const char*>(data), size); return; }
				if (!Ok || size > Left) { Ok = false; return; }
				std::memcpy(data, At, size);
				At += size;
				Left -= size;
			}
			template<typename T> void Value(T& value) {
				static_assert(std::is_trivially_copyable_v<T>);
				Raw(&value, sizeof(T));
			}
			void Flag(bool& value) {
				uint8_t byte = value ? 1 : 0;
				Value(byte);
				value = byte != 0;
			}
			template<typename E> void Enum(E& value, E last) {
				uint8_t byte = static_cast<uint8_t>(value);
				Value(byte);
				if (byte > static_cast<uint8_t>(last)) { Ok = false; return; }
				value = static_cast<E>(byte);
			}
			// A count is never believed beyond what the bytes left can hold
			size_t Count(size_t size, size_t elementBytes) {
				uint64_t count = size;
				Value(count);
				if (Reading && (!Ok || count > Left / elementBytes)) { Ok = false; return 0; }
				return static_cast<size_t>(count);
			}
			void String(std::string& value) {
				const size_t count = Count(value.size(), 1);
				if (Reading) value.resize(count);
				Raw(value.data(), count);
			}
			// Elements stored as they are
			template<typename T> void Array(std::vector<T>& values) {
				static_assert(std::is_trivially_copyable_v<T>);
				const size_t count = Count(values.size(), sizeof(T));
				if (Reading) values.resize(count);
				Raw(values.data(), count * sizeof(T));
			}
			// Elements with parts of their own, grown one by one while reading
			template<typename T, typename F> void List(std::vector<T>& values, F each) {
				const size_t count = Count(values.size(), 1);
				for (size_t i = 0; i < count && Ok; ++i) {
					if (Reading) values.emplace_back();
					each(values[i]);
				}
			}
			void Map(std::map<std::string, std::string>& values) {
				std::vector<std::pair<std::string, std::string>> pairs(values.begin(), values.end());
				List(pairs, [&](std::pair<std::string, std::string>& p) { String(p.first); String(p.second); });
				if (Reading) values.insert(pairs.begin(), pairs.end());
			}
		};

		void Visit(Archive& a, ModelTexture& t) {
			a.String(t.Path);
			a.Value(t.UVSet);
			a.Value(t.Offset);
			a.Value(t.Scale);
			a.Value(t.Rotation);
			a.Flag(t.Closest);
			a.Enum(t.WrapU, ModelTexture::Wrap::Mirror);
			a.Enum(t.WrapV, ModelTexture::Wrap::Mirror);
		}

		void Visit(Archive& a, ModelMaterialData& m) {
			a.String(m.Name);
			a.Value(m.BaseColor);
			Visit(a, m.BaseColorTexture);
			a.Value(m.Metallic);
			a.Value(m.Roughness);
			Visit(a, m.MetallicRoughnessTexture);
			Visit(a, m.MetallicTexture);
			Visit(a, m.RoughnessTexture);
			a.Flag(m.RoughnessFromGlossiness);
			Visit(a, m.NormalTexture);
			a.Value(m.NormalScale);
			Visit(a, m.OcclusionTexture);
			a.Value(m.OcclusionStrength);
			a.Value(m.Emissive);
			a.Value(m.EmissiveStrength);
			Visit(a, m.EmissiveTexture);
			a.Enum(m.AlphaMode, ModelAlphaMode::Blend);
			a.Value(m.AlphaCutoff);
			a.Flag(m.DoubleSided);
			a.Flag(m.Unlit);
			a.Flag(m.VertexColors);
			a.Value(m.IOR);
			a.Value(m.SpecularFactor);
			Visit(a, m.SpecularTexture);
			a.Value(m.SpecularColor);
			Visit(a, m.SpecularColorTexture);
			a.Value(m.Transmission);
			Visit(a, m.TransmissionTexture);
			a.Value(m.Thickness);
			a.Value(m.AttenuationDistance);
			a.Value(m.AttenuationColor);
			a.Value(m.Clearcoat);
			Visit(a, m.ClearcoatTexture);
			a.Value(m.ClearcoatRoughness);
			Visit(a, m.ClearcoatRoughnessTexture);
			Visit(a, m.ClearcoatNormalTexture);
			a.Value(m.SheenColor);
			Visit(a, m.SheenColorTexture);
			a.Value(m.SheenRoughness);
			Visit(a, m.SheenRoughnessTexture);
			a.Value(m.Anisotropy);
			a.Value(m.AnisotropyRotation);
			Visit(a, m.AnisotropyTexture);
		}

		void Visit(Archive& a, ModelMeshData& m) {
			a.Array(m.Vertices);
			a.Array(m.Indices);
			a.Array(m.BoneIDs);
			a.Array(m.BoneWeights);
			a.Array(m.BoneIDs2);
			a.Array(m.BoneWeights2);
			a.List(m.MorphTargets, [&](MorphTarget& t) {
				a.String(t.Name);
				a.Value(t.DefaultWeight);
				a.Array(t.Vertices);
				a.Array(t.PositionDeltas);
				a.Array(t.NormalDeltas);
			});
			a.Value(m.Material);
		}

		void Visit(Archive& a, Skeleton& s) {
			a.List(s.Nodes, [&](SkeletonNode& n) {
				a.String(n.Name);
				a.Value(n.Parent);
				a.Value(n.LocalBindTransform);
				a.Value(n.BoneIndex);
			});
			a.Array(s.BoneOffsets);
			// Bone names by index; the maps are filled again in the order the import filled them
			std::vector<std::string> names;
			if (!a.Reading) {
				names.resize(s.BoneOffsets.size());
				for (const auto& [name, index] : s.BoneIndexByName) names[index] = name;
			}
			a.List(names, [&](std::string& name) { a.String(name); });
			a.Value(s.GlobalInverse);
			if (!a.Reading || !a.Ok) return;
			if (names.size() != s.BoneOffsets.size()) { a.Ok = false; return; }
			for (size_t i = 0; i < names.size(); ++i) s.BoneIndexByName[names[i]] = static_cast<int>(i);
			for (size_t i = 0; i < s.Nodes.size(); ++i) s.NodeIndexByName[s.Nodes[i].Name] = static_cast<int>(i);
		}

		void Visit(Archive& a, AnimationClip& c) {
			a.String(c.Name);
			a.Value(c.DurationTicks);
			a.Value(c.TicksPerSecond);
			a.List(c.Channels, [&](AnimationChannel& channel) {
				a.Value(channel.NodeIndex);
				a.Array(channel.Positions);
				a.Array(channel.Rotations);
				a.Array(channel.Scales);
			});
			a.List(c.Morphs, [&](MorphChannel& morph) {
				a.String(morph.Key);
				a.Array(morph.Values);
			});
		}

		void Visit(Archive& a, ModelData& d) {
			a.List(d.Meshes, [&](ModelMeshData& m) { Visit(a, m); });
			a.List(d.Materials, [&](ModelMaterialData& m) { Visit(a, m); });
			a.List(d.Maps, [&](std::vector<ModelMapUse>& maps) {
				a.List(maps, [&](ModelMapUse& u) {
					a.Value(u.Slot);
					a.Value(u.Choice);
					a.Flag(u.Color);
					a.String(u.Reference);
				});
			});
			a.List(d.Images, [&](ModelImage& i) { a.String(i.Reference); a.Flag(i.Color); });
			a.Map(d.Embedded);
			bool rigged = d.Rig != nullptr;
			a.Flag(rigged);
			if (rigged) {
				if (a.Reading) d.Rig = CreateRef<Skeleton>();
				Visit(a, *d.Rig);
			}
			a.List(d.Animations, [&](Ref<AnimationClip>& clip) {
				if (a.Reading) clip = CreateRef<AnimationClip>();
				Visit(a, *clip);
			});
			a.List(d.Lights, [&](ModelLight& l) {
				a.String(l.Name);
				a.Enum(l.Type, ModelLight::Kind::Spot);
				a.Value(l.Color);
				a.Value(l.Intensity);
				a.Value(l.InnerConeDegrees);
				a.Value(l.OuterConeDegrees);
				a.Value(l.Position);
				a.Value(l.Direction);
			});
		}

		// The indices everything else trusts
		bool Consistent(const ModelData& d) {
			if (d.Maps.size() != d.Materials.size()) return false;
			const int nodes = d.Rig ? static_cast<int>(d.Rig->Nodes.size()) : 0;
			const int bones = d.Rig ? d.Rig->GetBoneCount() : 0;
			for (const ModelMeshData& m : d.Meshes) {
				const size_t count = m.Vertices.size();
				if (m.Material >= std::max<size_t>(d.Materials.size(), 1)) return false;
				for (uint32_t index : m.Indices)
					if (index >= count) return false;
				if (!m.BoneIDs.empty() && (m.BoneIDs.size() != count || m.BoneWeights.size() != count || m.BoneIDs2.size() != count || m.BoneWeights2.size() != count)) return false;
				for (const MorphTarget& t : m.MorphTargets) {
					if (t.PositionDeltas.size() != t.Vertices.size() || t.NormalDeltas.size() != t.Vertices.size()) return false;
					for (uint32_t index : t.Vertices)
						if (index >= count) return false;
				}
			}
			for (int i = 0; i < nodes; ++i) {
				const SkeletonNode& n = d.Rig->Nodes[i];
				if (n.Parent < -1 || n.Parent >= i || n.BoneIndex < -1 || n.BoneIndex >= bones) return false;
			}
			for (const Ref<AnimationClip>& clip : d.Animations)
				for (const AnimationChannel& c : clip->Channels)
					if (c.NodeIndex < 0 || c.NodeIndex >= nodes) return false;
			return true;
		}

		std::string Lower(std::string text) {
			std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
			return text;
		}

		// Source (from the project folder when it is inside) and options
		std::string KeyOf(const std::filesystem::path& projectDirectory, const std::filesystem::path& source, const ModelImportOptions& options) {
			std::error_code ec;
			std::filesystem::path path = std::filesystem::absolute(source, ec).lexically_normal();
			if (!projectDirectory.empty()) {
				const std::filesystem::path inside = path.lexically_relative(std::filesystem::absolute(projectDirectory, ec).lexically_normal());
				if (!inside.empty() && *inside.begin() != "..") path = inside;
			}
			std::string key = Lower(path.generic_string()) + "|";
			key += options.FlipUVs ? '1' : '0';
			key += options.GenerateNormals ? '1' : '0';
			key += options.GenerateTangents ? '1' : '0';
			key += options.Optimize ? '1' : '0';
			if (options.Weld) key += 'w';
			const auto* bytes = reinterpret_cast<const unsigned char*>(&options.Transform);
			for (size_t i = 0; i < sizeof(options.Transform); ++i) {
				char hex[3];
				std::snprintf(hex, sizeof(hex), "%02x", bytes[i]);
				key += hex;
			}
			return key;
		}

		std::filesystem::path EntryOf(const std::filesystem::path& directory, const std::string& key) {
			char name[32];
			std::snprintf(name, sizeof(name), "%016llx.lxmd", static_cast<unsigned long long>(Hash(key.data(), key.size())));
			return directory / name;
		}

		FileStamp StampOf(const std::filesystem::path& file, const std::string& name) {
			FileStamp stamp{ name };
			std::error_code ec;
			const uint64_t size = std::filesystem::file_size(file, ec);
			if (ec) return stamp;
			const auto time = std::filesystem::last_write_time(file, ec);
			if (ec) return stamp;
			stamp.Size = size;
			stamp.Time = time.time_since_epoch().count();
			return stamp;
		}

		std::string Unescape(const std::string& uri) {   // %20 and friends
			std::string out;
			for (size_t i = 0; i < uri.size(); ++i) {
				if (uri[i] == '%' && i + 2 < uri.size() && std::isxdigit(static_cast<unsigned char>(uri[i + 1])) && std::isxdigit(static_cast<unsigned char>(uri[i + 2]))) {
					out += static_cast<char>(std::stoi(uri.substr(i + 1, 2), nullptr, 16));
					i += 2;
				}
				else out += uri[i];
			}
			return out;
		}

		// Files the source takes its geometry (glTF buffers) or materials (OBJ libraries) from
		std::vector<std::string> Companions(const std::filesystem::path& source) {
			std::vector<std::string> names;
			const std::string extension = Lower(source.extension().string());
			if (extension != ".gltf" && extension != ".glb" && extension != ".obj") return names;
			std::ifstream file(source, std::ios::binary);
			if (extension == ".obj") {
				std::string line;
				while (std::getline(file, line)) {
					if (line.rfind("mtllib ", 0) != 0) continue;
					std::string name = line.substr(7);
					while (!name.empty() && std::isspace(static_cast<unsigned char>(name.back()))) name.pop_back();
					if (!name.empty()) names.push_back(name);
				}
				return names;
			}
			std::string json;
			if (extension == ".glb") {   // 12 bytes of header, then the JSON chunk: length, type, text
				uint32_t head[5] = {};
				if (!file.read(reinterpret_cast<char*>(head), sizeof(head)) || head[0] != 0x46546C67 || head[3] > (64u << 20)) return names;
				json.resize(head[3]);
				if (!file.read(json.data(), static_cast<std::streamsize>(json.size()))) return names;
			}
			else json.assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
			try {
				const YAML::Node document = YAML::Load(json);   // JSON is YAML
				for (const auto& buffer : document["buffers"]) {
					const std::string uri = buffer["uri"].as<std::string>(std::string());
					if (!uri.empty() && uri.rfind("data:", 0) != 0) names.push_back(Unescape(uri));
				}
			}
			catch (const YAML::Exception&) {}
			return names;
		}

	}

	std::vector<FileStamp> Stamp(const std::filesystem::path& source) {
		std::vector<FileStamp> stamps{ StampOf(source, {}) };
		if (stamps.front().Time == 0) return {};
		for (const std::string& name : Companions(source))
			stamps.push_back(StampOf(source.parent_path() / name, name));
		return stamps;
	}

	std::vector<Entry> Current(const std::filesystem::path& directory, const std::filesystem::path& projectDirectory) {
		std::vector<Entry> entries;
		std::error_code ec;
		for (std::filesystem::directory_iterator it(directory, ec), end; !ec && it != end; it.increment(ec)) {
			if (it->path().extension() != ".lxmd") continue;
			std::ifstream file(it->path(), std::ios::binary);
			Header header;
			if (!file.read(reinterpret_cast<char*>(&header), sizeof(header)) || header.Magic != kMagic || header.Version != kVersion) continue;
			std::string front(static_cast<size_t>(std::min<uint64_t>(header.Size, 64u << 10)), '\0');   // the key and the stamps come first
			if (!file.read(front.data(), static_cast<std::streamsize>(front.size()))) continue;
			Archive a;
			a.Reading = true;
			a.At = front.data();
			a.Left = front.size();
			std::string key;
			a.String(key);
			std::vector<FileStamp> stamps;
			a.List(stamps, [&](FileStamp& s) { a.String(s.Path); a.Value(s.Size); a.Value(s.Time); });
			const size_t bar = key.find('|');
			if (!a.Ok || stamps.empty() || bar == std::string::npos) continue;
			const std::filesystem::path name = key.substr(0, bar);
			if (name.is_absolute()) continue;   // outside the project: its path is another one in the game
			const std::filesystem::path source = projectDirectory / name;
			bool good = true;
			for (const FileStamp& s : stamps) {
				const FileStamp now = StampOf(s.Path.empty() ? source : source.parent_path() / s.Path, s.Path);
				good = good && now.Size == s.Size && now.Time == s.Time;
			}
			if (good) entries.push_back({ it->path(), source });
		}
		return entries;
	}

	bool Read(const std::filesystem::path& directory, const std::filesystem::path& projectDirectory,
		const std::filesystem::path& source, const ModelImportOptions& options, uint32_t importer, ModelData& out) {
		if (directory.empty()) return false;
		const std::string key = KeyOf(projectDirectory, source, options);
		const std::filesystem::path entry = EntryOf(directory, key);

		std::error_code ec;
		const uint64_t size = std::filesystem::file_size(entry, ec);
		if (ec || size < sizeof(Header)) return false;
		std::ifstream file(entry, std::ios::binary);
		Header header;
		if (!file.read(reinterpret_cast<char*>(&header), sizeof(header))) return false;
		if (header.Magic != kMagic || header.Version != kVersion || header.Importer != importer || header.Size != size - sizeof(header)) return false;
		std::string payload(static_cast<size_t>(header.Size), '\0');
		if (!file.read(payload.data(), static_cast<std::streamsize>(payload.size()))) return false;
		if (Hash(payload.data(), payload.size()) != header.Checksum) return false;

		Archive a;
		a.Reading = true;
		a.At = payload.data();
		a.Left = payload.size();
		std::string stored;
		a.String(stored);
		if (!a.Ok || stored != key) return false;
		std::vector<FileStamp> stamps;
		a.List(stamps, [&](FileStamp& s) { a.String(s.Path); a.Value(s.Size); a.Value(s.Time); });
		if (!a.Ok || stamps.empty()) return false;
		for (const FileStamp& s : stamps) {
			const FileStamp now = StampOf(s.Path.empty() ? source : source.parent_path() / s.Path, s.Path);
			if (now.Size != s.Size || now.Time != s.Time) return false;
		}
		ModelData data;
		Visit(a, data);
		if (!a.Ok || a.Left != 0 || !Consistent(data)) return false;
		// The files written for embedded textures must still be there
		for (const auto& [reference, written] : data.Embedded)
			if (!std::filesystem::exists(source.parent_path() / written, ec)) return false;
		out = std::move(data);
		return true;
	}

	void Write(const std::filesystem::path& directory, const std::filesystem::path& projectDirectory,
		const std::filesystem::path& source, const ModelImportOptions& options, uint32_t importer,
		const std::vector<FileStamp>& stamps, const ModelData& data) {
		if (directory.empty() || stamps.empty()) return;
		const std::string key = KeyOf(projectDirectory, source, options);

		Archive a;
		std::string stored = key;
		a.String(stored);
		std::vector<FileStamp> files = stamps;
		a.List(files, [&](FileStamp& s) { a.String(s.Path); a.Value(s.Size); a.Value(s.Time); });
		Visit(a, const_cast<ModelData&>(data));   // writing changes nothing

		Header header;
		header.Importer = importer;
		header.Size = a.Buffer.size();
		header.Checksum = Hash(a.Buffer.data(), a.Buffer.size());

		std::error_code ec;
		std::filesystem::create_directories(directory, ec);
		// Written aside and renamed: a reader never sees half a file
		const std::filesystem::path entry = EntryOf(directory, key);
		std::filesystem::path temp = entry;
		temp += ".tmp" + std::to_string(std::hash<std::thread::id>{}(std::this_thread::get_id()));
		{
			std::ofstream file(temp, std::ios::binary | std::ios::trunc);
			if (!file) return;
			file.write(reinterpret_cast<const char*>(&header), sizeof(header));
			file.write(a.Buffer.data(), static_cast<std::streamsize>(a.Buffer.size()));
			file.close();
			if (!file) { std::filesystem::remove(temp, ec); return; }
		}
		std::filesystem::rename(temp, entry, ec);
		if (ec) std::filesystem::remove(temp, ec);
	}

}
