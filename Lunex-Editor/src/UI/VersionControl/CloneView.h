#pragma once

/**
 * @file CloneView.h
 * @brief A project that lives in a server (GitHub...) brought to this computer, with git clone in the
 * background: address, folder, how far it is, cancel. Who shows it opens the project that comes.
 */

#include "Project/GitRepository.h"

#include <filesystem>
#include <functional>
#include <future>
#include <memory>
#include <string>
#include <vector>

namespace Lunex::UI {

	class CloneView {
	public:
		~CloneView();
		// The project file, when there is one in what was cloned
		std::function<void(const std::filesystem::path&)> OnCloned;

		void SetLocation(const std::string& folder) { if (m_Location.empty()) m_Location = folder; }
		void Draw(float width);
		bool IsCloning() const { return m_Work != nullptr; }

	private:
		void Start(const std::filesystem::path& target);
		void Finish();

		struct Work {
			std::future<GitResult> Result;
			GitProgress Progress;
			std::filesystem::path Target;
		};

		std::string m_Url, m_Location, m_Name;
		bool m_NameTyped = false;      // otherwise it follows the address
		std::unique_ptr<Work> m_Work;
		std::string m_Error;
		std::vector<std::filesystem::path> m_Found;   // several projects in one repository: which one
	};

}
