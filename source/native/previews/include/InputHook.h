#pragma once

#ifdef ORM_SKYRIM_VR
#	include <cstdint>
#endif

namespace openrm::input
{
#ifdef ORM_SKYRIM_VR
	// The VR companion installs the two checked slots as a pair.
	[[nodiscard]] std::uintptr_t Prepare(std::uintptr_t a_original);
#else
	void Install();
#endif
}
