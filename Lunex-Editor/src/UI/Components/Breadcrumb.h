/**
 * @file Breadcrumb.h
 * @brief A path as clickable segments with chevrons between them ("Assets > Models > Trees").
 */

#pragma once

#include "../UICore.h"

#include <string>
#include <vector>

namespace Lunex::UI {

	struct BreadcrumbItem {
		std::string label;
		std::string path;
	};

	struct BreadcrumbStyle {
		Color textColor = Color(0.60f, 0.63f, 0.67f, 1.0f);
		Color activeTextColor = Color(0.90f, 0.91f, 0.93f, 1.0f);
		Color separatorColor = Color(0.42f, 0.42f, 0.44f, 1.0f);
		Color hoverColor = Color(1.0f, 1.0f, 1.0f, 0.08f);
		float separatorSize = 10.0f;
	};

	class Breadcrumb {
	public:
		// Index of the clicked segment, -1 when none. Segments that do not fit are dropped from
		// the left (the last ones matter most) and an ellipsis stands for them.
		int Render(const std::string& id, const std::vector<BreadcrumbItem>& items, float maxWidth = 0.0f);

		BreadcrumbStyle& GetStyle() { return m_Style; }

	private:
		BreadcrumbStyle m_Style;
	};

	int RenderBreadcrumb(const std::string& id, const std::vector<BreadcrumbItem>& items);

} // namespace Lunex::UI
