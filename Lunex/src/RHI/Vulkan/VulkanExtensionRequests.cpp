#include "stpch.h"
#include "VulkanExtensionRequests.h"

namespace Lunex::RHI::Vk {

	namespace {
		std::vector<VulkanExtensionRequest>& Requests() {
			static std::vector<VulkanExtensionRequest> s;
			return s;
		}
	}

	void VulkanExtensionRequests::Add(VulkanExtensionRequest request) { Requests().push_back(std::move(request)); }
	const std::vector<VulkanExtensionRequest>& VulkanExtensionRequests::All() { return Requests(); }

}
