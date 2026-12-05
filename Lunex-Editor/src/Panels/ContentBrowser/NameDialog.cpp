#include "stpch.h"
#include "NameDialog.h"

#include "UI/LunexUI.h"

namespace Lunex {

	namespace {
		constexpr const char* kPopupId = "###NameDialog";   // one id whatever the title
	}

	void NameDialog::Open(const std::string& title, const std::string& prompt, const std::string& confirmLabel,
		const std::string& initialName, ConfirmFn onConfirm) {
		m_Title = title;
		m_Prompt = prompt;
		m_ConfirmLabel = confirmLabel;
		strncpy_s(m_Name, sizeof(m_Name), initialName.c_str(), _TRUNCATE);
		m_OnConfirm = std::move(onConfirm);
		m_OpenRequested = true;
	}

	void NameDialog::Render() {
		using namespace UI;
		const std::string id = m_Title + kPopupId;
		if (m_OpenRequested) {
			OpenPopup(id);
			m_OpenRequested = false;
		}

		CenterNextWindow();
		if (!BeginModal(id, nullptr, Size(400, 150))) return;

		TextStyled(m_Prompt);
		AddSpacing(SpacingValues::SM);

		if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
		ImGui::SetNextItemWidth(300);
		bool confirm = ImGui::InputText("##Name", m_Name, sizeof(m_Name), ImGuiInputTextFlags_EnterReturnsTrue);
		AddSpacing(SpacingValues::SM);

		confirm |= Button(m_ConfirmLabel, ButtonVariant::Primary, ButtonSize::Medium, Size(145, 0));
		SameLine();
		const bool cancel = Button("Cancel", ButtonVariant::Default, ButtonSize::Medium, Size(145, 0))
			|| ImGui::IsKeyPressed(ImGuiKey_Escape);

		if (confirm && m_OnConfirm) m_OnConfirm(m_Name);
		if (confirm || cancel) ImGui::CloseCurrentPopup();
		EndModal();
	}

}
