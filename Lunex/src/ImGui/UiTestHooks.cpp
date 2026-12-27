#include "stpch.h"
#include "UiTestHooks.h"

#include "Core/Application.h"

#include <imgui_internal.h>
#include "Core/WindowCapture.h"

#include <fstream>

#include <cstdarg>
#include <unordered_map>

namespace Lunex::UiTest {

	namespace {
		bool s_Enabled = false;
		std::vector<Item> s_Current, s_Last;
		std::unordered_map<ImGuiID, size_t> s_Index;   // ID -> its entry in s_Current
		std::function<void()> s_BeforeNewFrame;
	}

	void Enable(bool enabled) {
		s_Enabled = enabled;
		if (ImGui::GetCurrentContext()) ImGui::GetCurrentContext()->TestEngineHookItems = enabled;
	}

	bool IsEnabled() { return s_Enabled; }
	const std::vector<Item>& Items() { return s_Last; }

	void SetBeforeNewFrame(std::function<void()> callback) { s_BeforeNewFrame = std::move(callback); }

	void BeforeNewFrame() {
		if (!s_Enabled) return;
		ImGui::GetCurrentContext()->TestEngineHookItems = true;
		s_Last.swap(s_Current);
		s_Current.clear();
		s_Index.clear();
		if (s_BeforeNewFrame) s_BeforeNewFrame();
	}

	static void WriteBitmap(const std::filesystem::path& path, int width, int height, const std::vector<uint8_t>& rgba) {

		// 24-bit BMP, bottom-up rows padded to 4 bytes
		const uint32_t stride = (static_cast<uint32_t>(width) * 3 + 3) & ~3u;
		const uint32_t imageBytes = stride * static_cast<uint32_t>(height);
		std::vector<uint8_t> pixels(imageBytes, 0);
		for (int y = 0; y < height; ++y) {
			const uint8_t* row = &rgba[static_cast<size_t>(height - 1 - y) * width * 4];
			uint8_t* out = &pixels[static_cast<size_t>(y) * stride];
			for (int x = 0; x < width; ++x) { out[x * 3] = row[x * 4 + 2]; out[x * 3 + 1] = row[x * 4 + 1]; out[x * 3 + 2] = row[x * 4]; }
		}
		auto put16 = [](std::ofstream& o, uint16_t v) { o.put(static_cast<char>(v & 0xFF)); o.put(static_cast<char>(v >> 8)); };
		auto put32 = [](std::ofstream& o, uint32_t v) { for (int i = 0; i < 4; ++i) o.put(static_cast<char>((v >> (i * 8)) & 0xFF)); };
		std::ofstream out(path, std::ios::binary);
		put16(out, 0x4D42); put32(out, 14 + 40 + imageBytes); put32(out, 0); put32(out, 14 + 40);           // file header
		put32(out, 40); put32(out, static_cast<uint32_t>(width)); put32(out, static_cast<uint32_t>(height));  // info header
		put16(out, 1); put16(out, 24); put32(out, 0); put32(out, imageBytes); put32(out, 2835); put32(out, 2835); put32(out, 0); put32(out, 0);
		out.write(reinterpret_cast<const char*>(pixels.data()), static_cast<std::streamsize>(pixels.size()));
		if (!out.good()) LNX_LOG_ERROR("UI test: {0} could not be written", path.string());
	}

	void CaptureFrame(const std::filesystem::path& path) {
		Lunex::CaptureFrame(static_cast<GLFWwindow*>(Application::Get().GetWindow().GetNativeWindow()), [path](int width, int height, std::vector<uint8_t>&& rgba) {
			if (rgba.empty()) LNX_LOG_ERROR("UI test: the window could not be read for {0}", path.string());
			else WriteBitmap(path, width, height, rgba);
		});
	}

	void OnItemAdd(ImGuiContext* ctx, ImGuiID id, const ImRect& bb) {
		if (!s_Enabled) return;
		ImGuiWindow* window = ctx->CurrentWindow;
		Item item;
		item.ID = id;
		item.Min = bb.Min;
		item.Max = bb.Max;
		if (window) {
			item.ClipMin = window->ClipRect.Min;
			item.ClipMax = window->ClipRect.Max;
			item.Window = window->Name;
		}
		auto it = s_Index.find(id);
		if (it != s_Index.end()) { s_Current[it->second] = std::move(item); return; }
		s_Index[id] = s_Current.size();
		s_Current.push_back(std::move(item));
	}

	void OnItemInfo(ImGuiID id, const char* label, int flags) {
		if (!s_Enabled) return;
		auto it = s_Index.find(id);
		if (it == s_Index.end()) return;
		s_Current[it->second].Label = label ? label : "";
		s_Current[it->second].Flags = flags;
	}

}

// ImGui's test engine hooks (IMGUI_ENABLE_TEST_ENGINE, premake5.lua)
void ImGuiTestEngineHook_ItemAdd(ImGuiContext* ctx, ImGuiID id, const ImRect& bb, const ImGuiLastItemData*) {
	Lunex::UiTest::OnItemAdd(ctx, id, bb);
}

void ImGuiTestEngineHook_ItemInfo(ImGuiContext*, ImGuiID id, const char* label, ImGuiItemStatusFlags flags) {
	Lunex::UiTest::OnItemInfo(id, label, flags);
}

void ImGuiTestEngineHook_Log(ImGuiContext*, const char*, ...) {}

const char* ImGuiTestEngine_FindItemDebugLabel(ImGuiContext*, ImGuiID) { return nullptr; }
