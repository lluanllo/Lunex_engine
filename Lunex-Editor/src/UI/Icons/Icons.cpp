#include "stpch.h"
#include "Icons.h"

#include "../UICore.h"

#include <algorithm>
#include <cmath>

namespace Lunex::UI {

	namespace {
		constexpr float kPi = 3.14159265f;

		ImU32 WithAlpha(ImU32 c, int alpha) { return (c & 0x00FFFFFF) | (static_cast<ImU32>(alpha) << 24); }

		// Painter in icon units: (0,0) top left, (1,1) bottom right
		struct Painter {
			ImDrawList* DL;
			ImVec2 O;
			float S;
			ImU32 C;
			float T;   // stroke

			ImVec2 P(float x, float y) const { return ImVec2(O.x + x * S, O.y + y * S); }
			void Line(float x0, float y0, float x1, float y1) const { DL->AddLine(P(x0, y0), P(x1, y1), C, T); }
			void Tri(float x0, float y0, float x1, float y1, float x2, float y2) const { DL->AddTriangleFilled(P(x0, y0), P(x1, y1), P(x2, y2), C); }
			void Rect(float x0, float y0, float x1, float y1, float r = 0.0f) const { DL->AddRectFilled(P(x0, y0), P(x1, y1), C, r * S); }
			void Frame(float x0, float y0, float x1, float y1, float r = 0.0f) const { DL->AddRect(P(x0, y0), P(x1, y1), C, r * S, 0, T); }
			void Disc(float x, float y, float r) const { DL->AddCircleFilled(P(x, y), r * S, C); }
			void Ring(float x, float y, float r) const { DL->AddCircle(P(x, y), r * S, C, 0, T); }
			void Arc(float x, float y, float r, float a0, float a1) const {
				DL->PathArcTo(P(x, y), r * S, a0, a1);
				DL->PathStroke(C, 0, T);
			}
			// Arrow head at (x, y) pointing along angle a
			void Head(float x, float y, float a, float len) const {
				const float l = len, w = len * 0.75f;
				Tri(x, y, x - std::cos(a) * l - std::sin(a) * w * 0.5f, y - std::sin(a) * l + std::cos(a) * w * 0.5f,
					x - std::cos(a) * l + std::sin(a) * w * 0.5f, y - std::sin(a) * l - std::cos(a) * w * 0.5f);
			}
		};
	}

	void DrawIcon(ImDrawList* dl, Icon icon, ImVec2 pos, float size, ImU32 c) {
		Painter p{ dl, pos, size, c, std::max(1.2f, size * 0.09f) };
		switch (icon) {
			// ---------------- Transport ----------------
			case Icon::Play:      p.Tri(0.25f, 0.15f, 0.85f, 0.5f, 0.25f, 0.85f); break;
			case Icon::Pause:     p.Rect(0.22f, 0.15f, 0.42f, 0.85f, 0.03f); p.Rect(0.58f, 0.15f, 0.78f, 0.85f, 0.03f); break;
			case Icon::Stop:      p.Rect(0.2f, 0.2f, 0.8f, 0.8f, 0.06f); break;
			case Icon::JumpStart: p.Rect(0.15f, 0.18f, 0.27f, 0.82f); p.Tri(0.85f, 0.18f, 0.3f, 0.5f, 0.85f, 0.82f); break;
			case Icon::JumpEnd:   p.Rect(0.73f, 0.18f, 0.85f, 0.82f); p.Tri(0.15f, 0.18f, 0.7f, 0.5f, 0.15f, 0.82f); break;
			case Icon::PrevKey: {   // diamond + arrow to the left
				p.Tri(0.12f, 0.5f, 0.42f, 0.22f, 0.42f, 0.78f);
				p.DL->AddQuadFilled(p.P(0.68f, 0.22f), p.P(0.94f, 0.5f), p.P(0.68f, 0.78f), p.P(0.42f, 0.5f), c);
				break;
			}
			case Icon::NextKey:
				p.Tri(0.88f, 0.5f, 0.58f, 0.22f, 0.58f, 0.78f);
				p.DL->AddQuadFilled(p.P(0.32f, 0.22f), p.P(0.58f, 0.5f), p.P(0.32f, 0.78f), p.P(0.06f, 0.5f), c);
				break;
			case Icon::Loop:
				p.Arc(0.5f, 0.5f, 0.32f, -kPi * 0.85f, kPi * 0.55f);
				p.Head(0.5f + std::cos(kPi * 0.55f) * 0.32f, 0.5f + std::sin(kPi * 0.55f) * 0.32f, kPi * 0.55f + kPi * 0.5f, 0.2f);
				break;
			case Icon::Record:    p.Disc(0.5f, 0.5f, 0.3f); break;

			// ---------------- Navigation / files ----------------
			case Icon::Back:    p.Line(0.8f, 0.5f, 0.25f, 0.5f); p.Head(0.15f, 0.5f, kPi, 0.3f); break;
			case Icon::Forward: p.Line(0.2f, 0.5f, 0.75f, 0.5f); p.Head(0.85f, 0.5f, 0.0f, 0.3f); break;
			case Icon::Up:      p.Line(0.5f, 0.85f, 0.5f, 0.3f); p.Head(0.5f, 0.15f, -kPi * 0.5f, 0.3f); break;
			case Icon::Refresh:
				p.Arc(0.5f, 0.5f, 0.3f, -kPi * 0.25f, kPi * 1.45f);
				p.Head(0.5f + std::cos(-kPi * 0.25f) * 0.3f, 0.5f + std::sin(-kPi * 0.25f) * 0.3f, -kPi * 0.25f - kPi * 0.5f, 0.22f);
				break;
			case Icon::Folder:
				p.Rect(0.08f, 0.2f, 0.45f, 0.36f, 0.04f);
				p.Rect(0.08f, 0.3f, 0.92f, 0.82f, 0.06f);
				break;
			case Icon::FolderOpen:
				p.Rect(0.08f, 0.2f, 0.45f, 0.36f, 0.04f);
				p.DL->AddQuadFilled(p.P(0.08f, 0.3f), p.P(0.8f, 0.3f), p.P(0.8f, 0.45f), p.P(0.08f, 0.82f), WithAlpha(c, 160));
				p.DL->AddQuadFilled(p.P(0.22f, 0.45f), p.P(0.96f, 0.45f), p.P(0.82f, 0.82f), p.P(0.08f, 0.82f), c);
				break;
			case Icon::File:
				p.DL->AddQuadFilled(p.P(0.2f, 0.08f), p.P(0.62f, 0.08f), p.P(0.8f, 0.26f), p.P(0.2f, 0.26f), c);
				p.Rect(0.2f, 0.24f, 0.8f, 0.92f, 0.04f);
				break;
			case Icon::Search: p.Ring(0.42f, 0.42f, 0.25f); p.Line(0.6f, 0.6f, 0.86f, 0.86f); break;
			case Icon::Grid:
				for (int y = 0; y < 2; y++)
					for (int x = 0; x < 2; x++) p.Rect(0.1f + x * 0.46f, 0.1f + y * 0.46f, 0.44f + x * 0.46f, 0.44f + y * 0.46f, 0.05f);
				break;
			case Icon::List:
				for (int i = 0; i < 3; i++) { p.Rect(0.12f, 0.2f + i * 0.25f, 0.24f, 0.32f + i * 0.25f); p.Rect(0.32f, 0.22f + i * 0.25f, 0.88f, 0.3f + i * 0.25f); }
				break;
			case Icon::Plus:  p.Line(0.5f, 0.15f, 0.5f, 0.85f); p.Line(0.15f, 0.5f, 0.85f, 0.5f); break;
			case Icon::Close: p.Line(0.2f, 0.2f, 0.8f, 0.8f); p.Line(0.8f, 0.2f, 0.2f, 0.8f); break;
			case Icon::Settings: {   // gear
				p.Ring(0.5f, 0.5f, 0.2f);
				for (int i = 0; i < 8; i++) {
					const float a = i * kPi / 4.0f;
					p.Line(0.5f + std::cos(a) * 0.27f, 0.5f + std::sin(a) * 0.27f, 0.5f + std::cos(a) * 0.42f, 0.5f + std::sin(a) * 0.42f);
				}
				break;
			}

			case Icon::ChevronRight: p.Line(0.35f, 0.18f, 0.68f, 0.5f); p.Line(0.68f, 0.5f, 0.35f, 0.82f); break;
			case Icon::ChevronDown:  p.Line(0.18f, 0.35f, 0.5f, 0.68f); p.Line(0.5f, 0.68f, 0.82f, 0.35f); break;

			// ---------------- Asset types ----------------
			case Icon::AssetScene: {   // clapperboard
				p.Rect(0.1f, 0.4f, 0.9f, 0.88f, 0.05f);
				p.DL->AddQuadFilled(p.P(0.1f, 0.22f), p.P(0.86f, 0.1f), p.P(0.89f, 0.27f), p.P(0.13f, 0.36f), c);
				for (int i = 0; i < 3; i++)
					p.DL->AddLine(p.P(0.27f + i * 0.22f, 0.18f - i * 0.03f), p.P(0.36f + i * 0.22f, 0.31f - i * 0.03f), IM_COL32(0, 0, 0, 120), p.T);
				break;
			}
			case Icon::AssetMaterial:   // shaded sphere
				p.Disc(0.5f, 0.5f, 0.38f);
				dl->AddCircleFilled(p.P(0.56f, 0.56f), 0.3f * size, IM_COL32(0, 0, 0, 60));
				dl->AddCircleFilled(p.P(0.38f, 0.36f), 0.1f * size, IM_COL32(255, 255, 255, 140));
				break;
			case Icon::AssetImage:
				p.Frame(0.08f, 0.16f, 0.92f, 0.84f, 0.06f);
				p.Tri(0.16f, 0.76f, 0.42f, 0.4f, 0.66f, 0.76f);
				p.Tri(0.5f, 0.76f, 0.68f, 0.52f, 0.86f, 0.76f);
				p.Disc(0.7f, 0.34f, 0.08f);
				break;
			case Icon::AssetAudio:   // two beamed notes
				p.Line(0.36f, 0.24f, 0.36f, 0.74f); p.Line(0.8f, 0.14f, 0.8f, 0.64f);
				p.DL->AddQuadFilled(p.P(0.36f, 0.18f), p.P(0.8f, 0.08f), p.P(0.8f, 0.2f), p.P(0.36f, 0.3f), c);
				p.Disc(0.26f, 0.76f, 0.12f); p.Disc(0.7f, 0.66f, 0.12f);
				break;
			case Icon::AssetScript:   // </>
				p.Line(0.3f, 0.26f, 0.1f, 0.5f); p.Line(0.1f, 0.5f, 0.3f, 0.74f);
				p.Line(0.7f, 0.26f, 0.9f, 0.5f); p.Line(0.9f, 0.5f, 0.7f, 0.74f);
				p.Line(0.58f, 0.18f, 0.42f, 0.82f);
				break;
			case Icon::AssetShader: {   // three stacked layers
				for (int i = 2; i >= 0; i--) {
					const float y = 0.22f + i * 0.2f;
					p.DL->AddQuadFilled(p.P(0.5f, y - 0.14f), p.P(0.92f, y + 0.06f), p.P(0.5f, y + 0.26f), p.P(0.08f, y + 0.06f), WithAlpha(c, 255 - i * 70));
				}
				break;
			}
			case Icon::AssetPrefab: {   // cube outline with a solid top
				const ImVec2 top = p.P(0.5f, 0.08f), l = p.P(0.1f, 0.3f), r = p.P(0.9f, 0.3f), mid = p.P(0.5f, 0.52f);
				const ImVec2 bl = p.P(0.1f, 0.72f), br = p.P(0.9f, 0.72f), bot = p.P(0.5f, 0.94f);
				dl->AddQuadFilled(top, r, mid, l, c);
				dl->AddLine(l, bl, c, p.T); dl->AddLine(r, br, c, p.T); dl->AddLine(mid, bot, c, p.T);
				dl->AddLine(bl, bot, c, p.T); dl->AddLine(br, bot, c, p.T);
				break;
			}
			case Icon::AssetAnimation:   // keyframes on a track
				p.Line(0.06f, 0.5f, 0.94f, 0.5f);
				for (float x : { 0.22f, 0.5f, 0.78f })
					dl->AddQuadFilled(p.P(x, 0.3f), p.P(x + 0.14f, 0.5f), p.P(x, 0.7f), p.P(x - 0.14f, 0.5f), c);
				break;
			case Icon::AssetBlueprint:   // two nodes and a link
				p.Rect(0.06f, 0.14f, 0.42f, 0.46f, 0.06f);
				p.Rect(0.58f, 0.54f, 0.94f, 0.86f, 0.06f);
				dl->AddBezierCubic(p.P(0.42f, 0.3f), p.P(0.62f, 0.3f), p.P(0.38f, 0.7f), p.P(0.58f, 0.7f), c, p.T);
				break;
			case Icon::AssetFont:   // T with serifs
				p.Rect(0.14f, 0.14f, 0.86f, 0.26f, 0.02f);
				p.Rect(0.43f, 0.14f, 0.57f, 0.86f, 0.02f);
				p.Rect(0.32f, 0.8f, 0.68f, 0.88f, 0.02f);
				break;

			// ---------------- Viewport ----------------
			case Icon::Magnet:
				p.Arc(0.5f, 0.45f, 0.28f, kPi, kPi * 2.0f);
				p.Line(0.22f, 0.45f, 0.22f, 0.7f); p.Line(0.78f, 0.45f, 0.78f, 0.7f);
				p.Rect(0.14f, 0.7f, 0.3f, 0.86f); p.Rect(0.7f, 0.7f, 0.86f, 0.86f);
				break;
			case Icon::Wireframe: {   // wire sphere
				p.Ring(0.5f, 0.5f, 0.38f);
				p.DL->AddEllipse(p.P(0.5f, 0.5f), ImVec2(0.38f * size, 0.14f * size), c, 0.0f, 0, p.T * 0.8f);
				p.DL->AddEllipse(p.P(0.5f, 0.5f), ImVec2(0.14f * size, 0.38f * size), c, 0.0f, 0, p.T * 0.8f);
				break;
			}
			case Icon::Solid:
				p.Disc(0.5f, 0.5f, 0.38f);
				p.DL->AddCircleFilled(p.P(0.4f, 0.4f), 0.14f * size, WithAlpha(IM_COL32(255, 255, 255, 0), 90));
				break;
			case Icon::TriangleGroups: {   // a hexagon in triangles, some of them filled
				ImVec2 at[6];
				for (int i = 0; i < 6; i++) at[i] = p.P(0.5f + 0.4f * std::cos(kPi / 3.0f * i), 0.5f + 0.4f * std::sin(kPi / 3.0f * i));
				for (int i = 0; i < 6; i++) {
					if (i % 2 == 0) p.DL->AddTriangleFilled(p.P(0.5f, 0.5f), at[i], at[(i + 1) % 6], c);
					p.DL->AddLine(at[i], at[(i + 1) % 6], c, 1.2f);
				}
				break;
			}
			case Icon::Rendered:
				p.Ring(0.5f, 0.5f, 0.38f);
				p.DL->PathArcTo(p.P(0.5f, 0.5f), 0.38f * size, -kPi * 0.5f, kPi * 0.5f);
				p.DL->PathFillConvex(c);
				break;
			case Icon::BoxSelect: {
				const ImVec2 a = p.P(0.12f, 0.12f), b = p.P(0.88f, 0.88f);
				for (float t = 0.0f; t < 1.0f; t += 0.25f) {   // dashed frame
					const float t1 = t + 0.14f;
					dl->AddLine(ImVec2(a.x + (b.x - a.x) * t, a.y), ImVec2(a.x + (b.x - a.x) * t1, a.y), c, p.T);
					dl->AddLine(ImVec2(a.x + (b.x - a.x) * t, b.y), ImVec2(a.x + (b.x - a.x) * t1, b.y), c, p.T);
					dl->AddLine(ImVec2(a.x, a.y + (b.y - a.y) * t), ImVec2(a.x, a.y + (b.y - a.y) * t1), c, p.T);
					dl->AddLine(ImVec2(b.x, a.y + (b.y - a.y) * t), ImVec2(b.x, a.y + (b.y - a.y) * t1), c, p.T);
				}
				break;
			}
			case Icon::Move:
				p.Line(0.5f, 0.2f, 0.5f, 0.8f); p.Line(0.2f, 0.5f, 0.8f, 0.5f);
				p.Head(0.5f, 0.08f, -kPi * 0.5f, 0.18f); p.Head(0.5f, 0.92f, kPi * 0.5f, 0.18f);
				p.Head(0.08f, 0.5f, kPi, 0.18f); p.Head(0.92f, 0.5f, 0.0f, 0.18f);
				break;
			case Icon::Rotate:
				p.Arc(0.5f, 0.5f, 0.32f, kPi * 0.1f, kPi * 1.6f);
				p.Head(0.5f + std::cos(kPi * 1.6f) * 0.32f, 0.5f + std::sin(kPi * 1.6f) * 0.32f, kPi * 1.6f + kPi * 0.5f, 0.2f);
				break;
			case Icon::Scale:
				p.Frame(0.12f, 0.42f, 0.58f, 0.88f, 0.03f);
				p.Line(0.45f, 0.55f, 0.82f, 0.18f); p.Head(0.88f, 0.12f, -kPi * 0.25f, 0.2f);
				break;
			case Icon::Eye:
				p.DL->AddBezierQuadratic(p.P(0.08f, 0.5f), p.P(0.5f, 0.1f), p.P(0.92f, 0.5f), c, p.T);
				p.DL->AddBezierQuadratic(p.P(0.08f, 0.5f), p.P(0.5f, 0.9f), p.P(0.92f, 0.5f), c, p.T);
				p.Disc(0.5f, 0.5f, 0.13f);
				break;
			case Icon::Lock:
				p.Arc(0.5f, 0.42f, 0.2f, kPi, kPi * 2.0f);
				p.Line(0.3f, 0.42f, 0.3f, 0.5f); p.Line(0.7f, 0.42f, 0.7f, 0.5f);
				p.Rect(0.2f, 0.48f, 0.8f, 0.88f, 0.06f);
				break;

			// ---------------- Entity types (Blender outliner style) ----------------
			case Icon::EntityGroup:
				p.Rect(0.05f, 0.22f, 0.45f, 0.38f, 0.03f);
				p.Rect(0.05f, 0.32f, 0.95f, 0.85f, 0.05f);
				break;
			case Icon::EntityCamera:
				p.Rect(0.05f, 0.3f, 0.65f, 0.78f, 0.05f);
				p.Tri(0.62f, 0.54f, 0.97f, 0.28f, 0.97f, 0.8f);
				break;
			case Icon::EntitySun: {
				p.Disc(0.5f, 0.5f, 0.2f);
				for (int i = 0; i < 8; i++) {
					const float a = i * kPi / 4.0f;
					p.Line(0.5f + std::cos(a) * 0.31f, 0.5f + std::sin(a) * 0.31f, 0.5f + std::cos(a) * 0.46f, 0.5f + std::sin(a) * 0.46f);
				}
				break;
			}
			case Icon::EntityPointLight:
				p.Disc(0.5f, 0.4f, 0.3f);
				p.Rect(0.36f, 0.66f, 0.64f, 0.9f, 0.04f);
				break;
			case Icon::EntitySpotLight:
				p.Rect(0.38f, 0.08f, 0.62f, 0.28f, 0.04f);
				p.DL->AddTriangleFilled(p.P(0.5f, 0.22f), p.P(0.1f, 0.92f), p.P(0.9f, 0.92f), WithAlpha(c, 0x99));
				break;
			case Icon::EntityMesh: {
				const ImVec2 top = p.P(0.5f, 0.06f), l = p.P(0.08f, 0.28f), r = p.P(0.92f, 0.28f), mid = p.P(0.5f, 0.5f);
				const ImVec2 bl = p.P(0.08f, 0.74f), br = p.P(0.92f, 0.74f), bot = p.P(0.5f, 0.96f);
				dl->AddQuadFilled(top, r, mid, l, c);
				dl->AddQuadFilled(l, mid, bot, bl, WithAlpha(c, 0xC0));
				dl->AddQuadFilled(mid, r, br, bot, WithAlpha(c, 0x80));
				break;
			}
			case Icon::EntitySkinnedMesh:
				dl->AddLine(p.P(0.28f, 0.72f), p.P(0.72f, 0.28f), c, size * 0.18f);
				p.Disc(0.2f, 0.7f, 0.13f); p.Disc(0.3f, 0.82f, 0.13f);
				p.Disc(0.7f, 0.18f, 0.13f); p.Disc(0.82f, 0.3f, 0.13f);
				break;
			case Icon::EntitySprite:
				p.Frame(0.06f, 0.14f, 0.94f, 0.86f, 0.05f);
				p.Tri(0.16f, 0.78f, 0.42f, 0.44f, 0.66f, 0.78f);
				p.Disc(0.7f, 0.36f, 0.09f);
				break;
			case Icon::EntityParticles:
				p.Disc(0.25f, 0.7f, 0.13f); p.Disc(0.55f, 0.35f, 0.11f); p.Disc(0.8f, 0.72f, 0.09f); p.Disc(0.3f, 0.22f, 0.07f);
				break;
			case Icon::EntityEnvironment:
				p.Ring(0.5f, 0.5f, 0.42f);
				p.Line(0.08f, 0.5f, 0.92f, 0.5f);
				dl->AddBezierQuadratic(p.P(0.5f, 0.08f), p.P(0.22f, 0.5f), p.P(0.5f, 0.92f), c, p.T);
				dl->AddBezierQuadratic(p.P(0.5f, 0.08f), p.P(0.78f, 0.5f), p.P(0.5f, 0.92f), c, p.T);
				break;
			// ---------------- Settings pages ----------------
			case Icon::Render:   // camera back
				p.Frame(0.08f, 0.26f, 0.66f, 0.76f, 0.08f);
				p.Tri(0.66f, 0.51f, 0.92f, 0.3f, 0.92f, 0.72f);
				p.Disc(0.37f, 0.51f, 0.1f);
				break;
			case Icon::RayTracing: {   // ray bouncing off a surface towards a light
				p.Line(0.06f, 0.9f, 0.94f, 0.9f);
				p.Line(0.12f, 0.2f, 0.45f, 0.86f);
				p.Line(0.45f, 0.86f, 0.74f, 0.32f);
				p.Disc(0.8f, 0.2f, 0.11f);
				p.Head(0.45f, 0.86f, std::atan2(0.66f, 0.33f), 0.16f);
				break;
			}
			case Icon::Raster:   // triangle over pixel grid
				for (int i = 0; i < 4; i++) {
					p.Line(0.08f, 0.2f + i * 0.22f, 0.92f, 0.2f + i * 0.22f);
				}
				p.DL->AddTriangleFilled(p.P(0.5f, 0.1f), p.P(0.1f, 0.9f), p.P(0.9f, 0.9f), WithAlpha(c, 0xAA));
				break;
			case Icon::Physics:   // orbit
				p.Ring(0.5f, 0.5f, 0.17f);
				dl->AddEllipse(p.P(0.5f, 0.5f), ImVec2(0.44f * p.S, 0.2f * p.S), c, -0.5f, 0, p.T);
				p.Disc(0.86f, 0.3f, 0.09f);
				break;

			// ---------------- Editing ----------------
			case Icon::Duplicate:   // two sheets
				p.Frame(0.14f, 0.14f, 0.62f, 0.62f, 0.06f);
				p.Rect(0.38f, 0.38f, 0.86f, 0.86f, 0.06f);
				break;
			case Icon::Link:   // two chain links
				dl->AddEllipse(p.P(0.36f, 0.5f), ImVec2(0.24f * p.S, 0.14f * p.S), c, 0.0f, 0, p.T);
				dl->AddEllipse(p.P(0.64f, 0.5f), ImVec2(0.24f * p.S, 0.14f * p.S), c, 0.0f, 0, p.T);
				break;
			case Icon::Trash:
				p.Rect(0.16f, 0.2f, 0.84f, 0.28f, 0.02f);
				p.Rect(0.4f, 0.1f, 0.6f, 0.2f, 0.02f);
				p.DL->AddQuadFilled(p.P(0.22f, 0.32f), p.P(0.78f, 0.32f), p.P(0.72f, 0.9f), p.P(0.28f, 0.9f), c);
				break;
			case Icon::Pencil:
				p.DL->AddQuadFilled(p.P(0.62f, 0.14f), p.P(0.86f, 0.38f), p.P(0.38f, 0.86f), p.P(0.14f, 0.62f), c);
				p.Tri(0.14f, 0.62f, 0.38f, 0.86f, 0.08f, 0.92f);
				break;
			case Icon::Frame:   // corners around a dot
				for (int i = 0; i < 4; i++) {
					const float x = i % 2 ? 0.86f : 0.14f, y = i / 2 ? 0.86f : 0.14f;
					const float dx = i % 2 ? -0.24f : 0.24f, dy = i / 2 ? -0.24f : 0.24f;
					p.Line(x, y, x + dx, y);
					p.Line(x, y, x, y + dy);
				}
				p.Disc(0.5f, 0.5f, 0.1f);
				break;
			case Icon::Hierarchy:   // parent over two children
				p.Rect(0.36f, 0.1f, 0.64f, 0.34f, 0.04f);
				p.Rect(0.08f, 0.66f, 0.36f, 0.9f, 0.04f);
				p.Rect(0.64f, 0.66f, 0.92f, 0.9f, 0.04f);
				p.Line(0.5f, 0.34f, 0.5f, 0.5f);
				p.Line(0.22f, 0.5f, 0.78f, 0.5f);
				p.Line(0.22f, 0.5f, 0.22f, 0.66f);
				p.Line(0.78f, 0.5f, 0.78f, 0.66f);
				break;
			case Icon::Child:   // elbow to a new node
				p.Line(0.24f, 0.12f, 0.24f, 0.62f);
				p.Line(0.24f, 0.62f, 0.5f, 0.62f);
				p.Rect(0.5f, 0.46f, 0.82f, 0.78f, 0.05f);
				break;
			// ---------------- Menus of the editor ----------------
			case Icon::Save:   // floppy disk
				p.Frame(0.14f, 0.14f, 0.86f, 0.86f, 0.08f);
				p.Rect(0.32f, 0.14f, 0.68f, 0.38f);
				p.Rect(0.28f, 0.56f, 0.72f, 0.86f);
				break;
			case Icon::Undo:
				p.Arc(0.52f, 0.56f, 0.28f, -kPi * 0.8f, kPi * 0.5f);
				p.Head(0.16f, 0.5f, kPi * 0.62f, 0.3f);
				break;
			case Icon::Redo:
				p.Arc(0.48f, 0.56f, 0.28f, kPi * 0.5f, kPi * 1.8f);
				p.Head(0.84f, 0.5f, kPi * 0.38f, 0.3f);
				break;
			case Icon::Cut:   // scissors
				p.Ring(0.27f, 0.76f, 0.13f);
				p.Ring(0.73f, 0.76f, 0.13f);
				p.Line(0.35f, 0.66f, 0.7f, 0.1f);
				p.Line(0.65f, 0.66f, 0.3f, 0.1f);
				break;
			case Icon::Paste:   // clipboard
				p.Frame(0.18f, 0.18f, 0.82f, 0.92f, 0.07f);
				p.Rect(0.34f, 0.08f, 0.66f, 0.28f, 0.05f);
				p.Line(0.33f, 0.5f, 0.67f, 0.5f);
				p.Line(0.33f, 0.68f, 0.58f, 0.68f);
				break;
			case Icon::Exit:   // out of a door
				p.Line(0.5f, 0.14f, 0.16f, 0.14f);
				p.Line(0.16f, 0.14f, 0.16f, 0.86f);
				p.Line(0.16f, 0.86f, 0.5f, 0.86f);
				p.Line(0.4f, 0.5f, 0.75f, 0.5f);
				p.Head(0.9f, 0.5f, 0.0f, 0.28f);
				break;
			case Icon::History:   // clock
				p.Ring(0.5f, 0.5f, 0.38f);
				p.Line(0.5f, 0.5f, 0.5f, 0.26f);
				p.Line(0.5f, 0.5f, 0.68f, 0.6f);
				break;
			case Icon::Branch:
				p.Ring(0.28f, 0.2f, 0.11f);
				p.Ring(0.28f, 0.8f, 0.11f);
				p.Ring(0.74f, 0.34f, 0.11f);
				p.Line(0.28f, 0.31f, 0.28f, 0.69f);
				p.Line(0.74f, 0.45f, 0.74f, 0.54f);
				p.Line(0.74f, 0.54f, 0.28f, 0.62f);
				break;
			case Icon::Plugin:   // plug
				p.Line(0.36f, 0.08f, 0.36f, 0.32f);
				p.Line(0.64f, 0.08f, 0.64f, 0.32f);
				p.Rect(0.22f, 0.32f, 0.78f, 0.56f, 0.06f);
				p.Rect(0.34f, 0.54f, 0.66f, 0.7f, 0.08f);
				p.Line(0.5f, 0.7f, 0.5f, 0.94f);
				break;
			case Icon::Console:
				p.Frame(0.08f, 0.16f, 0.92f, 0.84f, 0.08f);
				p.Line(0.22f, 0.36f, 0.38f, 0.5f);
				p.Line(0.38f, 0.5f, 0.22f, 0.64f);
				p.Line(0.48f, 0.66f, 0.72f, 0.66f);
				break;
			case Icon::Chart:
				p.Rect(0.14f, 0.54f, 0.3f, 0.86f, 0.03f);
				p.Rect(0.42f, 0.3f, 0.58f, 0.86f, 0.03f);
				p.Rect(0.7f, 0.14f, 0.86f, 0.86f, 0.03f);
				break;
			case Icon::Timeline:
				p.Line(0.08f, 0.24f, 0.92f, 0.24f);
				p.Rect(0.14f, 0.42f, 0.56f, 0.56f, 0.04f);
				p.Rect(0.4f, 0.68f, 0.86f, 0.82f, 0.04f);
				p.Line(0.48f, 0.1f, 0.48f, 0.92f);
				break;
			case Icon::Interface:   // a window with its parts
				p.Frame(0.1f, 0.14f, 0.9f, 0.86f, 0.07f);
				p.Line(0.1f, 0.34f, 0.9f, 0.34f);
				p.Rect(0.22f, 0.46f, 0.46f, 0.74f, 0.03f);
				p.Line(0.56f, 0.52f, 0.78f, 0.52f);
				p.Line(0.56f, 0.68f, 0.72f, 0.68f);
				break;
			case Icon::Keyboard:
				p.Frame(0.06f, 0.24f, 0.94f, 0.76f, 0.07f);
				for (int i = 0; i < 4; i++) p.Rect(0.17f + i * 0.18f, 0.36f, 0.27f + i * 0.18f, 0.46f);
				p.Line(0.3f, 0.62f, 0.7f, 0.62f);
				break;
			case Icon::Palette:
				p.Ring(0.5f, 0.5f, 0.38f);
				p.Disc(0.34f, 0.4f, 0.075f);
				p.Disc(0.52f, 0.3f, 0.075f);
				p.Disc(0.68f, 0.44f, 0.075f);
				break;
			case Icon::Package:   // box
				p.Line(0.5f, 0.08f, 0.88f, 0.28f); p.Line(0.88f, 0.28f, 0.88f, 0.72f); p.Line(0.88f, 0.72f, 0.5f, 0.92f);
				p.Line(0.5f, 0.92f, 0.12f, 0.72f); p.Line(0.12f, 0.72f, 0.12f, 0.28f); p.Line(0.12f, 0.28f, 0.5f, 0.08f);
				p.Line(0.12f, 0.28f, 0.5f, 0.48f); p.Line(0.88f, 0.28f, 0.5f, 0.48f); p.Line(0.5f, 0.48f, 0.5f, 0.92f);
				break;
			case Icon::Info:
				p.Ring(0.5f, 0.5f, 0.4f);
				p.Disc(0.5f, 0.3f, 0.06f);
				p.Line(0.5f, 0.45f, 0.5f, 0.72f);
				break;
			case Icon::Hand:
				for (int i = 0; i < 4; i++) { const float x = 0.36f + 0.14f * static_cast<float>(i); p.Line(x, i == 0 || i == 3 ? 0.24f : 0.13f, x, 0.52f); }
				p.Line(0.36f, 0.62f, 0.17f, 0.45f);
				p.Line(0.17f, 0.45f, 0.36f, 0.82f);
				p.Line(0.36f, 0.82f, 0.46f, 0.9f); p.Line(0.46f, 0.9f, 0.68f, 0.9f); p.Line(0.68f, 0.9f, 0.78f, 0.72f); p.Line(0.78f, 0.72f, 0.78f, 0.5f);
				break;
			case Icon::Punch:
				p.Line(0.1f, 0.5f, 0.52f, 0.5f); p.Head(0.62f, 0.5f, 0.0f, 0.22f);
				p.Line(0.76f, 0.14f, 0.76f, 0.86f);
				p.Line(0.88f, 0.3f, 0.88f, 0.7f);
				break;
			case Icon::Burst:
				p.Disc(0.5f, 0.5f, 0.1f);
				for (int i = 0; i < 8; i++) {
					const float a = kPi * 0.25f * static_cast<float>(i), out = i % 2 ? 0.34f : 0.44f;
					p.Line(0.5f + std::cos(a) * 0.2f, 0.5f + std::sin(a) * 0.2f, 0.5f + std::cos(a) * out, 0.5f + std::sin(a) * out);
				}
				break;
			case Icon::Wind:
				// Three lines of air, the ends of two curled
				p.Line(0.08f, 0.36f, 0.58f, 0.36f); p.Line(0.58f, 0.36f, 0.7f, 0.29f); p.Line(0.7f, 0.29f, 0.7f, 0.18f); p.Line(0.7f, 0.18f, 0.58f, 0.13f); p.Line(0.58f, 0.13f, 0.5f, 0.2f);
				p.Line(0.08f, 0.53f, 0.92f, 0.53f);
				p.Line(0.2f, 0.7f, 0.66f, 0.7f); p.Line(0.66f, 0.7f, 0.77f, 0.77f); p.Line(0.77f, 0.77f, 0.75f, 0.88f); p.Line(0.75f, 0.88f, 0.62f, 0.9f);
				break;
			case Icon::EntityEmpty:
			default:
				p.Line(0.5f, 0.08f, 0.5f, 0.92f);
				p.Line(0.08f, 0.5f, 0.92f, 0.5f);
				p.Line(0.22f, 0.78f, 0.78f, 0.22f);
				break;
		}
	}

	bool IconButton(const char* id, Icon icon, const IconButtonProps& props) {
		const ImVec2 pos = ImGui::GetCursorScreenPos();
		const ImVec2 size(props.Size, props.Size);
		ImGui::BeginDisabled(!props.Enabled);
		const bool clicked = ImGui::InvisibleButton(id, size);
		ImGui::EndDisabled();
		const bool hovered = ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled);
		const bool held = ImGui::IsItemActive();

		ImDrawList* dl = ImGui::GetWindowDrawList();
		const ImVec2 end(pos.x + size.x, pos.y + size.y);
		const float rounding = props.Size * 0.2f;
		if (props.Selected) dl->AddRectFilled(pos, end, Colors::Primary().WithAlpha(held ? 1.0f : hovered ? 0.95f : 0.8f).ToImU32(), rounding);
		else if (hovered && props.Enabled) dl->AddRectFilled(pos, end, IM_COL32(255, 255, 255, held ? 46 : 28), rounding);

		ImU32 color = props.Selected ? IM_COL32(255, 255, 255, 255) : props.Color;
		if (!props.Enabled) color = WithAlpha(color, 90);
		const float inset = props.Size * props.Padding;
		DrawIcon(dl, icon, ImVec2(pos.x + inset, pos.y + inset), props.Size - inset * 2.0f, color);

		if (props.Tooltip && hovered) ImGui::SetTooltip("%s", props.Tooltip);
		return clicked && props.Enabled;
	}

	bool RemoveButton(const char* tooltip) {
		return IconButton("##remove", Icon::Close, { .Size = ImGui::GetFrameHeight(), .Tooltip = tooltip, .Color = ImGui::GetColorU32(ImGuiCol_TextDisabled), .Padding = 0.3f });
	}

}
