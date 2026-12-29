#include "stpch.h"
#include "CodeWorkspace.h"

#include "Core/Platform.h"
#include "Log/Log.h"
#include "Project/Export/GameExporter.h"
#include "Project/Project.h"
#include "Scripting/ScriptBuild.h"
#include "ShaderReference.h"

#include <fstream>
#include <set>
#include <sstream>

namespace Lunex::CodeWorkspace {

	namespace {
		namespace fs = std::filesystem;
		constexpr const char* kMark = "Made by the Lunex editor: it is written again when files are added, changes here are lost";

		std::string Read(const fs::path& path) {
			std::ifstream in(path, std::ios::binary);
			std::ostringstream text;
			text << in.rdbuf();
			return text.str();
		}

		std::string Utf8(const fs::path& path);

		// Visual Studio asks to load a project again when its file is touched: only when it changes
		bool WriteChanged(const fs::path& path, std::string text) {
			std::string lines;
			lines.reserve(text.size() + text.size() / 20);
			for (char c : text) { if (c == '\n') lines += '\r'; lines += c; }
			std::error_code error;
			if (fs::exists(path, error) && Read(path) == lines) return true;
			fs::create_directories(path.parent_path(), error);
			std::ofstream out(path, std::ios::binary | std::ios::trunc);
			out << lines;
			out.close();
			if (!out) LNX_LOG_ERROR("Could not write {0}", Utf8(path));
			return static_cast<bool>(out);
		}

		std::string Utf8(const fs::path& path) {
			const auto text = fs::path(path).make_preferred().u8string();
			return std::string(text.begin(), text.end());
		}

		std::string Xml(const std::string& text) {
			std::string out;
			for (char c : text) {
				if (c == '&') out += "&amp;"; else if (c == '<') out += "&lt;"; else if (c == '>') out += "&gt;"; else if (c == '"') out += "&quot;"; else out += c;
			}
			return out;
		}

		// The same for the same text, so that the files do not change from one time to another
		std::string Guid(const std::string& of) {
			uint64_t a = 14695981039346656037ull, b = 1099511628211ull;
			for (unsigned char c : of) { a = (a ^ c) * 1099511628211ull; b = (b ^ (c + 31u)) * 14695981039346656037ull; }
			char text[48];
			std::snprintf(text, sizeof(text), "{%08X-%04X-%04X-%04X-%012llX}", static_cast<uint32_t>(a >> 32), static_cast<uint32_t>(a >> 16) & 0xFFFFu, static_cast<uint32_t>(a) & 0xFFFFu,
				static_cast<uint32_t>(b >> 48) & 0xFFFFu, static_cast<unsigned long long>(b & 0xFFFFFFFFFFFFull));
			return text;
		}

		struct Item { fs::path Path; std::string Filter, Kind; };   // Kind: ClCompile, ClInclude, None

		void Gather(const fs::path& assets, std::vector<Item>& items) {
			std::error_code error;
			for (fs::recursive_directory_iterator it(assets, fs::directory_options::skip_permission_denied, error), end; it != end && !error; it.increment(error)) {
				const std::string name = Utf8(it->path().filename());   // (.string() throws with a name that Windows cannot write in its code page)
				if (it->is_directory(error) && (name == "bin" || name == "bin-int")) { it.disable_recursion_pending(); continue; }
				std::string extension = Utf8(it->path().extension());
				std::transform(extension.begin(), extension.end(), extension.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
				const char* kind = extension == ".cpp" ? "ClCompile" : extension == ".h" || extension == ".hpp" || extension == ".inl" ? "ClInclude" :
					extension == ".lushader" || extension == ".glsl" || extension == ".luplugin" ? "None" : nullptr;
				if (kind) items.push_back({ it->path(), Utf8(it->path().parent_path().lexically_relative(assets)), kind });
			}
		}

		// The colours of the shaders: Visual Studio reads the languages of the user from here
		void InstallColours() {
			const fs::path home = Platform::HomeDir();
			if (!home.empty()) WriteChanged(home / ".vs" / "Extensions" / "Lunex Shader" / "Syntaxes" / "lushader.json", ShaderReference::Grammar());
		}
	}

	fs::path Write() {
		const Ref<Project> project = Project::GetActive();
		if (!project || project->GetProjectPath().empty()) return {};
		std::error_code error;
		const fs::path folder = fs::absolute(project->GetProjectDirectory(), error).lexically_normal();
		const fs::path assets = fs::absolute(project->GetAssetDirectory(), error).lexically_normal();
		const fs::path file = fs::absolute(project->GetProjectPath(), error).lexically_normal();
		const fs::path editor = fs::absolute(GameExporter::FindEngineDirectory(), error).lexically_normal();   // (the folder of the editor's own assets)
		// (as the scripts are compiled: with the headers wherever the editor was started from)
		const fs::path root = ScriptBuild::EngineRoot(folder), engine = root.empty() ? editor.parent_path() : fs::weakly_canonical(root, error), api = engine / "Lunex-ScriptCore" / "src";

		std::string name;
		for (char c : project->GetName()) name += std::strchr("<>:\"/\\|?*", c) ? '_' : c;
		if (name.empty()) name = "Game";
		// (one that someone made by hand with that name stays)
		if (fs::exists(folder / (name + ".vcxproj"), error) && Read(folder / (name + ".vcxproj")).find(kMark) == std::string::npos) name += ".Lunex";
		const fs::path solution = folder / (name + ".sln"), projectFile = folder / (name + ".vcxproj"), reference = folder / "Cache" / "VisualStudio" / "Shader Reference.lushader";
		InstallColours();
		WriteChanged(reference, ShaderReference::Text());

		std::vector<Item> items;
		Gather(assets, items);
		for (const char* header : { "LunexScriptingAPI.h", "LunexServices.h", "LunexPlugin.h" }) if (fs::exists(api / header, error)) items.push_back({ api / header, "Lunex", "ClInclude" });
		items.push_back({ reference, "Lunex", "None" });
		std::sort(items.begin(), items.end(), [](const Item& a, const Item& b) { return a.Path < b.Path; });
		const auto shown = [&](const fs::path& path) {
			const fs::path relative = path.lexically_relative(folder);
			return Xml(Utf8(relative.empty() || *relative.begin() == ".." ? path : relative));
		};

		const std::string id = Guid(Utf8(file)), sources = Guid(Utf8(file) + "/solution");
		const std::string build = "\"" + Utf8(Platform::ExecutablePath()) + "\" --check-code \"" + Utf8(file) + "\"";
		const std::string includes = Utf8(api) + ";" + Utf8(engine / "Lunex" / "src") + ";" + Utf8(engine / "vendor" / "spdlog" / "include") + ";" + Utf8(engine / "vendor" / "glm") + ";$(VC_IncludePath);$(WindowsSDK_IncludePath)";
		std::ostringstream p;
		p << "<?xml version=\"1.0\" encoding=\"utf-8\"?>\n<!-- " << kMark << " -->\n"
			"<Project DefaultTargets=\"Build\" xmlns=\"http://schemas.microsoft.com/developer/msbuild/2003\">\n"
			"  <ItemGroup Label=\"ProjectConfigurations\">\n    <ProjectConfiguration Include=\"Lunex|x64\">\n      <Configuration>Lunex</Configuration>\n      <Platform>x64</Platform>\n    </ProjectConfiguration>\n  </ItemGroup>\n"
			"  <PropertyGroup Label=\"Globals\">\n    <VCProjectVersion>17.0</VCProjectVersion>\n    <ProjectGuid>" << id << "</ProjectGuid>\n    <Keyword>MakeFileProj</Keyword>\n    <RootNamespace>" << Xml(name) << "</RootNamespace>\n    <WindowsTargetPlatformVersion>10.0</WindowsTargetPlatformVersion>\n  </PropertyGroup>\n"
			"  <Import Project=\"$(VCTargetsPath)\\Microsoft.Cpp.Default.props\" />\n"
			// (the toolset of the Visual Studio that opens it)
			"  <PropertyGroup Label=\"Configuration\">\n    <ConfigurationType>Makefile</ConfigurationType>\n    <PlatformToolset>$(DefaultPlatformToolset)</PlatformToolset>\n  </PropertyGroup>\n"
			"  <Import Project=\"$(VCTargetsPath)\\Microsoft.Cpp.props\" />\n"
			"  <PropertyGroup>\n"
			"    <OutDir>$(ProjectDir)Cache\\VisualStudio\\</OutDir>\n    <IntDir>$(ProjectDir)Cache\\VisualStudio\\</IntDir>\n"
			"    <NMakeBuildCommandLine>" << Xml(build) << "</NMakeBuildCommandLine>\n"
			"    <NMakeReBuildCommandLine>" << Xml(build + " --all") << "</NMakeReBuildCommandLine>\n"
			"    <NMakeCleanCommandLine></NMakeCleanCommandLine>\n"
			"    <NMakeOutput>" << Xml(Utf8(Platform::ExecutablePath())) << "</NMakeOutput>\n"
			"    <NMakePreprocessorDefinitions>LUNEX_SCRIPT_EXPORT;GLM_ENABLE_EXPERIMENTAL;"
#if defined(LN_DEBUG)
			"LN_DEBUG;_DEBUG"
#else
			"LN_RELEASE;NDEBUG"
#endif
			";_WINDLL;_MT;_DLL</NMakePreprocessorDefinitions>\n"
			"    <NMakeIncludeSearchPath>" << Xml(includes) << "</NMakeIncludeSearchPath>\n"
			"    <AdditionalOptions>/std:c++20 /utf-8 /EHsc</AdditionalOptions>\n"
			"    <LocalDebuggerCommand>" << Xml(Utf8(Platform::ExecutablePath())) << "</LocalDebuggerCommand>\n"
			"    <LocalDebuggerCommandArguments>" << Xml("\"" + Utf8(file) + "\"") << "</LocalDebuggerCommandArguments>\n"
			"    <LocalDebuggerWorkingDirectory>" << Xml(Utf8(editor)) << "</LocalDebuggerWorkingDirectory>\n"
			"    <DebuggerFlavor>WindowsLocalDebugger</DebuggerFlavor>\n"
			"  </PropertyGroup>\n  <ItemGroup>\n";
		for (const Item& item : items) p << "    <" << item.Kind << " Include=\"" << shown(item.Path) << "\" />\n";
		p << "  </ItemGroup>\n  <Import Project=\"$(VCTargetsPath)\\Microsoft.Cpp.targets\" />\n</Project>\n";

		std::set<std::string> folders;
		std::ostringstream f;
		f << "<?xml version=\"1.0\" encoding=\"utf-8\"?>\n<Project ToolsVersion=\"4.0\" xmlns=\"http://schemas.microsoft.com/developer/msbuild/2003\">\n  <ItemGroup>\n";
		for (const Item& item : items) {
			const std::string filter = item.Filter == "." ? std::string() : item.Filter;
			if (filter.empty()) continue;
			for (size_t slash = filter.find('\\'); slash != std::string::npos; slash = filter.find('\\', slash + 1)) folders.insert(filter.substr(0, slash));
			folders.insert(filter);
			f << "    <" << item.Kind << " Include=\"" << shown(item.Path) << "\">\n      <Filter>" << Xml(filter) << "</Filter>\n    </" << item.Kind << ">\n";
		}
		f << "  </ItemGroup>\n  <ItemGroup>\n";
		for (const std::string& one : folders) f << "    <Filter Include=\"" << Xml(one) << "\">\n      <UniqueIdentifier>" << Guid(one) << "</UniqueIdentifier>\n    </Filter>\n";
		f << "  </ItemGroup>\n</Project>\n";

		std::ostringstream s;
		s << "\nMicrosoft Visual Studio Solution File, Format Version 12.00\n# " << kMark << "\n# Visual Studio Version 17\nVisualStudioVersion = 17.0.31903.59\nMinimumVisualStudioVersion = 10.0.40219.1\n"
			"Project(\"{8BC9CEB8-8B4A-11D0-8D11-00A0C91BC942}\") = \"" << name << "\", \"" << name << ".vcxproj\", \"" << id << "\"\nEndProject\n"
			"Global\n\tGlobalSection(SolutionConfigurationPlatforms) = preSolution\n\t\tLunex|x64 = Lunex|x64\n\tEndGlobalSection\n"
			"\tGlobalSection(ProjectConfigurationPlatforms) = postSolution\n\t\t" << id << ".Lunex|x64.ActiveCfg = Lunex|x64\n\t\t" << id << ".Lunex|x64.Build.0 = Lunex|x64\n\tEndGlobalSection\n"
			"\tGlobalSection(SolutionProperties) = preSolution\n\t\tHideSolutionNode = FALSE\n\tEndGlobalSection\n"
			"\tGlobalSection(ExtensibilityGlobals) = postSolution\n\t\tSolutionGuid = " << sources << "\n\tEndGlobalSection\nEndGlobal\n";

		const bool written = WriteChanged(projectFile, p.str()) && WriteChanged(folder / (name + ".vcxproj.filters"), f.str()) && WriteChanged(solution, s.str());
		return written ? solution : fs::path();
	}

}
