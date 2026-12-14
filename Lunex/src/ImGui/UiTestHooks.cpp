#include "stpch.h"
#include "UiTestHooks.h"

#include "Core/Application.h"

#include <imgui_internal.h>
#include <GLFW/glfw3.h>
#define GLFW_EXPOSE_NATIVE_WIN32
#include <GLFW/glfw3native.h>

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

	bool CaptureWindow(const std::filesystem::path& path) {
		HWND hwnd = glfwGetWin32Window(static_cast<GLFWwindow*>(Application::Get().GetWindow().GetNativeWindow()));
		RECT rect{};
		if (!hwnd || !GetClientRect(hwnd, &rect)) return false;
		const int width = rect.right - rect.left, height = rect.bottom - rect.top;
		if (width <= 0 || height <= 0) return false;

		HDC windowDC = GetDC(hwnd);
		HDC memoryDC = CreateCompatibleDC(windowDC);
		HBITMAP bitmap = CreateCompatibleBitmap(windowDC, width, height);
		HGDIOBJ old = SelectObject(memoryDC, bitmap);
		// PW_CLIENTONLY | PW_RENDERFULLCONTENT: the composed image, also of Vulkan swap chains
		const bool printed = PrintWindow(hwnd, memoryDC, 0x1 | 0x2) != 0;

		BITMAPINFOHEADER header{};
		header.biSize = sizeof(header);
		header.biWidth = width;
		header.biHeight = height;   // bottom-up, as BMP files store it
		header.biPlanes = 1;
		header.biBitCount = 24;
		header.biCompression = BI_RGB;
		const int stride = (width * 3 + 3) & ~3;
		std::vector<uint8_t> pixels(static_cast<size_t>(stride) * height);
		GetDIBits(memoryDC, bitmap, 0, height, pixels.data(), reinterpret_cast<BITMAPINFO*>(&header), DIB_RGB_COLORS);
		SelectObject(memoryDC, old);
		DeleteObject(bitmap);
		DeleteDC(memoryDC);
		ReleaseDC(hwnd, windowDC);
		if (!printed) return false;

		BITMAPFILEHEADER file{};
		file.bfType = 0x4D42;
		file.bfOffBits = sizeof(file) + sizeof(header);
		file.bfSize = file.bfOffBits + static_cast<DWORD>(pixels.size());
		std::ofstream out(path, std::ios::binary);
		out.write(reinterpret_cast<const char*>(&file), sizeof(file));
		out.write(reinterpret_cast<const char*>(&header), sizeof(header));
		out.write(reinterpret_cast<const char*>(pixels.data()), pixels.size());
		return out.good();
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
