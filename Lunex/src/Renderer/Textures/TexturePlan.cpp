#include "stpch.h"
#include "TexturePlan.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace Lunex::TextureStreaming {

	namespace {
		constexpr uint32_t kMostBias = 3;
		constexpr size_t kMostOut = 8, kMostOutFull = 48;

		uint32_t MostDropped(const Item& item) {
			uint32_t dropped = 0;
			while ((item.Size >> (dropped + 1)) >= kSmallest) dropped++;
			return dropped;
		}

		// Levels bigger than what `pixels` can show
		uint32_t Above(const Item& item, float pixels) {
			if (!(pixels > 0.0f)) return MostDropped(item);
			const float spare = std::log2(static_cast<float>(item.Size) / pixels);
			return spare > 0.0f ? std::min(static_cast<uint32_t>(spare), MostDropped(item)) : 0u;
		}

		// Frees `needed` bytes with the levels that are not seen, the largest first. False: there are none left
		bool TakeOut(const std::vector<Item>& items, uint64_t needed, size_t most, uint32_t bias, std::vector<Step>& steps) {
			std::vector<std::pair<uint64_t, Step>> out;   // what it frees
			for (uint32_t i = 0; i < items.size(); i++) {
				if (items[i].Busy) continue;
				// (a margin: what is at the edge of a level would go out and in again)
				Item seen = items[i];
				seen.Pixels *= 1.25f;
				const uint32_t dropped = Unseen(seen, bias);
				if (dropped > seen.Dropped) out.push_back({ BytesOf(seen, seen.Dropped) - BytesOf(seen, dropped), { i, dropped } });
			}
			std::sort(out.begin(), out.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
			uint64_t freed = 0;
			for (const auto& [bytes, step] : out) {
				if (freed >= needed || steps.size() >= most) break;
				freed += bytes;
				steps.push_back(step);
			}
			return !out.empty();
		}
	}

	uint64_t BytesOf(const Item& item, uint32_t dropped) { return item.Bytes >> (2 * dropped); }

	uint32_t Unseen(const Item& item, uint32_t bias) { return std::min(Above(item, item.Pixels) + bias, MostDropped(item)); }

	std::vector<Step> Plan(const std::vector<Item>& items, uint64_t used, uint64_t limit, uint32_t& bias) {
		std::vector<Step> steps;
		if (used > limit) {
			const uint64_t over = used - limit;
			// Nothing that is not seen is left: everything a level less
			if (!TakeOut(items, over, over > limit / 32 ? kMostOutFull : kMostOut, bias, steps) && bias < kMostBias) bias++;
			return steps;
		}

		if (bias > 0 && used < limit / 100 * 85) bias--;
		std::vector<std::pair<uint32_t, Step>> in;   // the levels it lacks
		for (uint32_t i = 0; i < items.size(); i++) {
			if (items[i].Busy) continue;
			const uint32_t wanted = Unseen(items[i], bias);
			if (wanted < items[i].Dropped) in.push_back({ items[i].Dropped - wanted, { i, wanted } });
		}
		std::stable_sort(in.begin(), in.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
		uint64_t room = limit - used, missing = 0;
		for (const auto& [lack, step] : in) {
			// (while it is copied both are in memory)
			const uint64_t bytes = BytesOf(items[step.Item], step.Dropped);
			if (bytes > room) { if (missing == 0) missing = bytes - room; continue; }
			room -= bytes;
			steps.push_back(step);
		}
		// What lacks most does not fit: what is not seen makes room for it, and it comes in the next time
		if (missing > 0 && steps.empty()) TakeOut(items, missing, kMostOut, bias, steps);
		return steps;
	}

}
