#include <std_include.hpp>
#include "loader/component_loader.hpp"
#include "game/game.hpp"

#include <utils/hook.hpp>

// The 2026 menus call functions that only the 2026 exe has
namespace menu_functions
{
	namespace
	{
		constexpr size_t engine_function_count = 270;
		constexpr size_t missing_function_count = 14;

		// The last entry stays empty and ends the table
		game::hks::luaL_Reg engine_functions[engine_function_count + missing_function_count + 1]{};
	}

	class component final : public component_interface
	{
	public:
		void post_unpack() override
		{
			const auto returns_false = reinterpret_cast<game::hks::lua_function>(SELECT_VALUE(0x1401C85C0, 0x1401FA550)); // IsPS4
			const auto returns_true = reinterpret_cast<game::hks::lua_function>(SELECT_VALUE(0x1401C85E0, 0x1401FA5F0)); // IsPC

			const game::hks::luaL_Reg missing_functions[missing_function_count] =
			{
				{"CheckGameLicense", returns_false},
				{"EnterCampaignDuringCloudSync", returns_false},
				{"FetchEntitlements", returns_false},
				{"IsFullscreenAllowed", returns_false},
				{"IsGamepadPS4", returns_false},
				{"IsGamepadPS5", returns_false},
				{"IsGamerProfileDataLoaded", returns_true},
				{"IsSPJoinSessionEnabled", returns_false},
				{"IsUGCRestricted", returns_false},
				{"IsUbiConnectStreamingDevice", returns_false},
				{"IsUsingGDK", returns_false},
				{"IsUsingUbiConnect", returns_false},
				{"OpenXboxApp", returns_false},
				{"ShouldDisplayUnresolvedXUIDsPopup", returns_false},
			};

			const auto* original = reinterpret_cast<const game::hks::luaL_Reg*>(SELECT_VALUE(0x140714FB0, 0x1408393D0));
			auto* end = std::copy_n(original, engine_function_count, engine_functions);
			std::ranges::copy(missing_functions, end);

			utils::hook::inject(SELECT_VALUE(0x1401CA206, 0x1401FE466) + 3, engine_functions);
		}
	};
}

REGISTER_COMPONENT(menu_functions::component)
