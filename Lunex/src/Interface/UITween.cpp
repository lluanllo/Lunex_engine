#include "stpch.h"
#include "UITween.h"

#include <algorithm>
#include <cctype>
#include <cmath>

namespace Lunex {

	const std::vector<std::string>& UIEaseNames() {
		static const std::vector<std::string> names = { "Linear", "In", "Out", "In Out", "Back Out", "Elastic Out", "Bounce Out" };
		return names;
	}

	UIEase UIEaseByName(const std::string& name) {
		auto plain = [](const std::string& s) {
			std::string o;
			for (char c : s) if (c != ' ') o += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
			return o;
		};
		const auto& names = UIEaseNames();
		for (size_t i = 0; i < names.size(); i++) if (plain(names[i]) == plain(name)) return static_cast<UIEase>(i);
		return UIEase::Out;
	}

	float Ease(UIEase ease, float t) {
		t = std::clamp(t, 0.0f, 1.0f);
		const float u = 1.0f - t;
		switch (ease) {
			case UIEase::In: return t * t * t;
			case UIEase::Out: return 1.0f - u * u * u;
			case UIEase::InOut: return t < 0.5f ? 4.0f * t * t * t : 1.0f - 4.0f * u * u * u;
			case UIEase::BackOut: { const float c = 1.70158f; return 1.0f - (c + 1.0f) * u * u * u + c * u * u; }
			case UIEase::ElasticOut: return t <= 0.0f ? 0.0f : t >= 1.0f ? 1.0f : std::exp2(-10.0f * t) * std::sin((t * 10.0f - 0.75f) * 2.0943951f) + 1.0f;
			case UIEase::BounceOut: {
				const float n = 7.5625f, d = 2.75f;
				if (t < 1.0f / d) return n * t * t;
				if (t < 2.0f / d) { t -= 1.5f / d; return n * t * t + 0.75f; }
				if (t < 2.5f / d) { t -= 2.25f / d; return n * t * t + 0.9375f; }
				t -= 2.625f / d;
				return n * t * t + 0.984375f;
			}
			default: return t;
		}
	}

	bool UITween::Advance(float dt, float& value) {
		Time += dt;
		const float time = Time - Delay;
		if (time <= 0.0f) { value = From; return true; }
		const float length = std::max(Duration, 1e-4f);
		const int loop = static_cast<int>(std::floor(time / length));
		const bool over = Loops > 0 && loop >= Loops;
		const float t = over ? 1.0f : time / length - static_cast<float>(loop);
		const bool back = PingPong && ((over ? Loops - 1 : loop) % 2) == 1;
		value = From + (To - From) * Ease(Curve, back ? 1.0f - t : t);
		return !over;
	}
}
