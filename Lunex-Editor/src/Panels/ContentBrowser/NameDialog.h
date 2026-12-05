#pragma once

/**
 * @file NameDialog.h
 * @brief Modal that asks for a name (new folder, rename). Enter or the confirm button
 * passes the text to the callback; Cancel or Escape closes it.
 */

#include <functional>
#include <string>

namespace Lunex {

	class NameDialog {
	public:
		using ConfirmFn = std::function<void(const std::string&)>;

		void Open(const std::string& title, const std::string& prompt, const std::string& confirmLabel,
			const std::string& initialName, ConfirmFn onConfirm);
		void Render();

	private:
		std::string m_Title;
		std::string m_Prompt;
		std::string m_ConfirmLabel;
		char m_Name[256] = {};
		ConfirmFn m_OnConfirm;
		bool m_OpenRequested = false;
	};

}
