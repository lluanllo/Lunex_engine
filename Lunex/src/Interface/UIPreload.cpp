#include "stpch.h"
#include "UIPreload.h"

#include "Core/JobSystem/JobSystem.h"
#include "Interface/UIItems.h"
#include "Project/Project.h"
#include "Renderer/Textures/TextureLibrary.h"

#include <unordered_map>

namespace Lunex {

	void UIPreload::Begin(entt::registry& registry) {
		std::unordered_map<std::string, size_t> known;
		for (const entt::entity e : registry.view<UIElementComponent>()) {
			const auto& element = registry.get<UIElementComponent>(e);
			if (!element.Font.empty()) m_Fonts.push_back(e);
			if (element.ImagePath.empty() || element.LoadedImage == element.ImagePath) continue;
			const auto [it, isNew] = known.emplace(element.ImagePath, m_Images.size());
			if (isNew) {
				const std::filesystem::path file = Project::ResolveAssetPath(element.ImagePath);
				std::error_code error;
				if (!std::filesystem::is_regular_file(file, error)) { known.erase(it); continue; }   // as when it is drawn: nothing
				Image image;
				image.Path = element.ImagePath;
				image.Data = CreateRef<Texture2D::DecodedImage>();
				image.Pending = JobSystem::Get().CreateCounter(1);
				JobSystem::Get().ScheduleIO([data = image.Data, path = file.string()] { *data = Texture2D::DecodeFromFile(path); }, image.Pending);
				m_Images.push_back(std::move(image));
			}
			m_Images[it->second].Users.push_back(e);
		}
	}

	PreloadStep UIPreload::Step(entt::registry& registry) {
		if (!m_Begun) {
			m_Begun = true;
			Begin(registry);
			return PreloadStep::More;
		}
		const auto elementOf = [&](entt::entity e) { return registry.valid(e) ? registry.try_get<UIElementComponent>(e) : nullptr; };
		if (!m_Fonts.empty()) {
			if (const auto* element = elementOf(m_Fonts.back())) GameUI::FontOf(*element);
			m_Fonts.pop_back();
			return PreloadStep::More;
		}
		if (m_Images.empty()) return PreloadStep::Done;
		for (size_t i = 0; i < m_Images.size(); i++) {
			if (!JobSystem::Get().Poll(m_Images[i].Pending)) continue;
			const Image image = std::move(m_Images[i]);
			m_Images.erase(m_Images.begin() + i);
			if (!image.Data->IsValid()) return PreloadStep::More;   // (the log says why)
			const Ref<Texture2D> texture = Texture2D::CreateFromDecoded(*image.Data);
			TextureLibrary::Track(texture);
			for (const entt::entity e : image.Users) {
				auto* element = elementOf(e);
				if (!element || element->ImagePath != image.Path) continue;
				element->RuntimeImage = texture;
				element->LoadedImage = image.Path;
			}
			return PreloadStep::More;
		}
		return PreloadStep::Waiting;
	}

}
