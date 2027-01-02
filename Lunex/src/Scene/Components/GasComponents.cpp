#include "stpch.h"
#include "GasComponents.h"

#include <cmath>

namespace Lunex {

	GasDomainComponent& GasDomainComponent::operator=(const GasDomainComponent& other) {
		if (this == &other) return *this;
#define LNX_COPY(Field) Field = other.Field;
		LNX_GAS_DOMAIN_FIELDS(LNX_COPY)
#undef LNX_COPY
		Asset = other.Asset;
		Values = other.Values;
		Feeds = other.Feeds;
		Sound = other.Sound;
		State.Graph.reset();
		State.Epoch++;
		State.Time = 0.0;
		return *this;
	}

	bool GasSourceComponent::IsFeeding() const {
		if (!Enabled) return false;
		double t = Age - static_cast<double>(Delay);
		if (t < 0.0) return false;
		if (Duration <= 0.0f) return true;
		if (Repeat > 0.0f) t = std::fmod(t, static_cast<double>(std::max(Repeat, Duration)));
		return t < static_cast<double>(Duration);
	}

	bool GasSourceComponent::StartedSince(double before) const {
		const double first = Delay;
		if (Age < first) return false;
		if (before < first || before == 0.0) return true;
		const double every = Duration > 0.0f ? Repeat : 0.0f;
		return every > 0.0 && std::floor((Age - first) / every) > std::floor((before - first) / every);
	}

}
