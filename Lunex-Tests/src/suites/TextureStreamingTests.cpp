// Texture streaming: what leaves the video memory when it runs out and what comes back. A scene that
// fits is not touched, what is seen near stays whole, and a memory that is stable does not go in circles
#include "../Suite.h"
#include "stpch.h"
#include "Renderer/Textures/TexturePlan.h"

#include <cstdio>
#include <limits>

namespace Suite_TextureStreaming {

	using namespace Lunex::TextureStreaming;
	int g_Pass = 0, g_Fail = 0;

	void Check(bool ok, const char* what) {
		if (ok) { g_Pass++; return; }
		g_Fail++;
		printf("FAIL %s\n", what);
	}

	constexpr uint64_t MB = 1024 * 1024;
	const float kWhole = std::numeric_limits<float>::max();

	Item Texture(uint32_t size, float pixels, uint32_t dropped = 0) {
		Item item;
		item.Size = size;
		item.Bytes = static_cast<uint64_t>(size) * size / 2 * 4 / 3;
		item.Pixels = pixels;
		item.Dropped = dropped;
		return item;
	}

	uint64_t Taken(const std::vector<Item>& items) {
		uint64_t bytes = 0;
		for (const Item& item : items) bytes += BytesOf(item, item.Dropped);
		return bytes;
	}

	// Until nothing changes; the number of rounds (`most`: it never settled)
	int Settle(std::vector<Item>& items, uint64_t other, uint64_t limit, uint32_t& bias, int most = 200) {
		int quiet = 0;
		for (int round = 0; round < most; round++) {
			const uint32_t before = bias;
			const std::vector<Step> steps = Plan(items, other + Taken(items), limit, bias);
			for (const Step& step : steps) items[step.Item].Dropped = step.Dropped;
			quiet = steps.empty() && bias == before ? quiet + 1 : 0;
			if (quiet >= 3) return round;
		}
		return most;
	}

	int RunSuite() {
		// ---- What is not seen ----
		Check(Unseen(Texture(4096, 4096.0f), 0) == 0 && Unseen(Texture(4096, 9000.0f), 0) == 0, "seen at its size or bigger: whole");
		Check(Unseen(Texture(4096, 1024.0f), 0) == 2, "seen at a quarter: two levels less");
		Check(Unseen(Texture(4096, 1100.0f), 0) == 1, "never smaller than it is seen");
		Check(Unseen(Texture(4096, 0.0f), 0) == 4 && Unseen(Texture(4096, 1.0f), 3) == 4, "never under 256");
		Check(Unseen(Texture(256, 0.0f), 0) == 0 && Unseen(Texture(128, 0.0f), 2) == 0, "small textures are left alone");
		Check(Unseen(Texture(4096, kWhole), 0) == 0 && Unseen(Texture(4096, kWhole), 1) == 1, "who does not say how big it sees it needs it whole");

		// ---- It fits ----
		uint32_t bias = 0;
		std::vector<Item> items = { Texture(4096, 0.0f), Texture(4096, 100.0f), Texture(2048, kWhole) };
		Check(Plan(items, 500 * MB, 1000 * MB, bias).empty() && bias == 0, "a scene that fits is not touched");

		// ---- It does not ----
		items.clear();
		for (int i = 0; i < 40; i++) items.push_back(Texture(4096, 6000.0f));   // near
		for (int i = 0; i < 60; i++) items.push_back(Texture(4096, 600.0f));    // far
		for (int i = 0; i < 60; i++) items.push_back(Texture(4096, 0.0f));      // hidden
		const uint64_t other = 3000 * MB;
		bias = 0;
		const uint64_t limit = other + 900 * MB;   // (whole they take 1707 MB)
		Check(Settle(items, other, limit, bias) < 60, "it settles");
		Check(other + Taken(items) <= limit, "it fits in the end");
		bool near = true, unseen = true;
		for (int i = 0; i < 40; i++) near = near && items[i].Dropped == 0;
		for (int i = 40; i < 100; i++) unseen = unseen && items[i].Dropped <= 2;
		Check(near && bias == 0, "what is near stays whole while there is something else to take from");
		Check(unseen, "what is far keeps the levels it is seen with");

		// ---- A hidden one comes to the hands ----
		int hidden = 100;
		while (items[hidden].Dropped == 0) hidden++;
		items[hidden].Pixels = 5000.0f;
		Settle(items, other, limit, bias);
		Check(items[hidden].Dropped == 0, "what comes near comes back whole");
		Check(other + Taken(items) <= limit, "and it still fits");

		// ---- Too much even so ----
		std::vector<Item> all(100, Texture(4096, 6000.0f));
		bias = 0;
		Check(Settle(all, other, other + 500 * MB, bias) < 100 && other + Taken(all) <= other + 500 * MB && bias > 0, "everything a level less when all of it is near");
		Check(Settle(all, other, other + 5000 * MB, bias) < 100 && bias == 0 && all[0].Dropped == 0 && all[99].Dropped == 0, "and whole again when there is room");

		// ---- One that is being read waits ----
		std::vector<Item> busy = { Texture(4096, 6000.0f, 2) };
		busy[0].Busy = true;
		bias = 0;
		Check(Plan(busy, 0, 1000 * MB, bias).empty(), "nothing is asked twice");
		busy[0].Busy = false;
		Check(Plan(busy, 995 * MB, 1000 * MB, bias).empty(), "nothing comes back without room for it");
		Check(Plan(busy, 900 * MB, 1000 * MB, bias).size() == 1, "with room it does");

		printf("%d passed, %d failed\n", g_Pass, g_Fail);
		return g_Fail ? 1 : 0;
	}

}

static LunexTests::Registrar s_Register("TextureStreaming", &Suite_TextureStreaming::RunSuite);
