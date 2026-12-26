#include "stpch.h"
#include "ForceField.h"

#include <algorithm>
#include <cmath>

namespace Lunex {

	namespace {
		constexpr float kAirDensity = 1.2f;   // kg/m3

		// 0..1 inside of the area, 0 out of it
		float Weight(const ForceField::Shape& f, const glm::vec3& p) {
			const auto area = static_cast<ForceField::Area>(static_cast<int>(f.Middle.w));
			if (area == ForceField::Area::Everywhere) return 1.0f;
			const glm::vec3 q = 2.0f * glm::vec3(f.ToArea * glm::vec4(p, 1.0f));
			float d;
			if (area == ForceField::Area::Box) d = std::max(std::abs(q.x), std::max(std::abs(q.y), std::abs(q.z)));
			else if (area == ForceField::Area::Sphere) d = glm::length(q);
			else {
				// Opens from a third of its width, at the back, to all of it
				const float along = 0.5f - 0.5f * q.z;
				if (along < 0.0f) return 0.0f;
				d = std::max(along, glm::length(glm::vec2(q)) / glm::mix(0.34f, 1.0f, along));
			}
			return d >= 1.0f ? 0.0f : glm::mix(1.0f, 1.0f - d, f.Power.w);
		}

		// Around 0, between -1 and 1: waves of several lengths that go with the wind
		float GustAt(const ForceField::Shape& f, const glm::vec3& p) {
			const glm::vec3 axis(f.Axis);
			const float k = 6.2831853f * f.Gust.y, w = k * std::max(std::abs(f.Power.x), 1.0f) * 0.6f, t = f.Gust.z;
			const float along = glm::dot(p, axis) * k;
			const glm::vec3 side = (p - axis * glm::dot(p, axis)) * k;
			return 0.5f * std::sin(along - w * t + 0.7f * std::sin(side.x + side.z)) + 0.3f * std::sin(along * 0.37f - w * 0.41f * t + side.y + 1.3f)
				+ 0.2f * std::sin(along * 2.3f - w * 2.1f * t + side.x * 1.7f - side.z * 1.1f + 4.1f);
		}

		// Eddies that neither gather nor spread (an ABC flow, two sizes of it)
		glm::vec3 EddiesAt(glm::vec3 q, float t) {
			const auto flow = [](const glm::vec3& a) {
				return glm::vec3(std::sin(a.z) + 0.8f * std::cos(a.y), 0.9f * std::sin(a.x) + std::cos(a.z), 0.8f * std::sin(a.y) + 0.9f * std::cos(a.x));
			};
			const glm::vec3 big = flow(q + glm::vec3(0.31f, 0.23f, -0.27f) * t);
			const glm::vec3 r(0.8f * q.x + 0.6f * q.z, q.y, 0.8f * q.z - 0.6f * q.x);
			const glm::vec3 small_ = flow(r * 2.17f - glm::vec3(0.53f, -0.37f, 0.41f) * t);
			return 0.55f * big + 0.35f * glm::vec3(0.8f * small_.x - 0.6f * small_.z, small_.y, 0.6f * small_.x + 0.8f * small_.z);   // (turned back)
		}
	}

	glm::vec3 ForceField::From(const glm::vec3& at, float& distance) const {
		const auto kind = static_cast<Kind>(static_cast<int>(Data.Axis.w));
		const glm::vec3 middle(Data.Middle), axis(Data.Axis);
		if (kind != Kind::Wind && kind != Kind::Push) {
			const glm::vec3 to = middle - at;
			distance = glm::length(to);
			return distance > 1e-4f ? to / distance : -axis;
		}
		// Against the wind, up to the side it comes in by
		distance = 25.0f;
		if (static_cast<Area>(static_cast<int>(Data.Middle.w)) != Area::Everywhere) {
			const glm::vec3 q(Data.ToArea * glm::vec4(at, 1.0f)), way(glm::mat3(Data.ToArea) * -axis);
			for (int i = 0; i < 3; i++) if (std::abs(way[i]) > 1e-6f) distance = std::min(distance, std::max(((way[i] > 0.0f ? 0.5f : -0.5f) - q[i]) / way[i], 0.0f));
		}
		return -axis;
	}

	void FieldEffect::Add(const FieldEffect& other, float share) {
		Air += other.Air * share;
		Blow = std::min(Blow + other.Blow * share, 1.0f);
		Push += other.Push * share;
		Thick += other.Thick * share;
	}

	glm::vec3 FieldEffect::Move(const glm::vec3& velocity, float follow, float dt) const {
		glm::vec3 v = velocity + Push * dt;
		if (Blow > 0.0f) v += (Air - v) * (1.0f - std::exp(-follow * Blow * dt));
		return Thick > 0.0f ? v * std::exp(-Thick * dt) : v;
	}

	FieldEffect ForceFields::Of(const ForceField& field, const glm::vec3& p) {
		const ForceField::Shape& f = field.Data;
		FieldEffect e;
		const float w = Weight(f, p);
		if (w <= 0.0f) return e;
		const glm::vec3 axis(f.Axis), middle(f.Middle);
		const float strength = f.Power.x * w;
		switch (static_cast<ForceField::Kind>(static_cast<int>(f.Axis.w))) {
			case ForceField::Kind::Wind:
				e.Air = axis * strength * (1.0f + f.Gust.x * GustAt(f, p));
				e.Blow = 1.0f;
				break;
			case ForceField::Kind::Push:
				e.Push = axis * strength;
				break;
			case ForceField::Kind::Attract: {
				const glm::vec3 to = middle - p;
				const float r = glm::length(to);
				if (r > 1e-4f) e.Push = to / r * strength * std::min(r * 4.0f, 1.0f);   // (gently at the very middle)
				break;
			}
			case ForceField::Kind::Vortex: {
				const glm::vec3 to = p - middle, out = to - axis * glm::dot(to, axis);
				const float r = glm::length(out);
				const glm::vec3 away = r > 1e-4f ? out / r : glm::vec3(0.0f);
				e.Air = (glm::cross(axis, away) * strength - away * f.Power.y * w) * std::min(r * 2.0f, 1.0f) + axis * f.Power.z * w;
				e.Blow = 1.0f;
				break;
			}
			case ForceField::Kind::Turbulence:
				e.Air = EddiesAt((p - middle) * 6.2831853f * f.Gust.y, f.Gust.z * 2.0f) * strength;
				e.Blow = 1.0f;
				break;
			case ForceField::Kind::Thick:
				e.Thick = std::max(strength, 0.0f);
				break;
		}
		return e;
	}

	FieldEffect ForceFields::At(const glm::vec3& point) const {
		FieldEffect sum;
		for (const ForceField& f : Items) sum.Add(Of(f, point));
		return sum;
	}

	ForceFields ForceFields::Near(uint32_t what, const glm::vec3& min, const glm::vec3& max) const {
		ForceFields near_;
		for (const ForceField& f : Items)
			if ((f.Acts & what) && glm::all(glm::lessThanEqual(f.Min, max)) && glm::all(glm::greaterThanEqual(f.Max, min))) near_.Items.push_back(f);
		return near_;
	}

	glm::vec3 AirOnFace(const FieldEffect& air, const glm::vec3& velocity, const glm::vec3& normal, float area, float dt) {
		const float against = -glm::dot(air.Air - velocity, normal);
		if (against <= 0.0f || air.Blow <= 0.0f) return glm::vec3(0.0f);
		return normal * (-0.5f * kAirDensity * 1.1f * against * against * area * air.Blow * dt);
	}

}
