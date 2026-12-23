#include <std_include.hpp>
#include "loader/component_loader.hpp"
#include "game/game.hpp"

#include <utils/hook.hpp>

// The 2026 game files dropped the bandwidth spike report from the match data that this exe still writes.
// Without this, ending a private match drops to the menu with an error.
namespace match_data
{
	namespace
	{
		utils::hook::detour write_bandwidth_spikes_hook;

		bool has_bandwidth_spikes()
		{
			static const auto field = utils::hook::invoke<uint32_t>(0x140431C70, "numBandwidthSpikes", 0);

			char state[64]{};
			auto used = 0;
			auto* definition = utils::hook::invoke<void*>(0x1404E6560, "mp/matchData.def", 131328);
			utils::hook::invoke<void>(0x1404E7010, definition, state);
			return utils::hook::invoke<bool>(0x1404E7300, state, &field, 1, &used);
		}

		int64_t write_bandwidth_spikes_stub(void* match_data)
		{
			const auto* recording = *reinterpret_cast<char**>(0x14458E7D0);
			const auto* spikes = *reinterpret_cast<char**>(0x141E04B08);
			if (*reinterpret_cast<const int*>(recording + 16) && spikes[16] && !has_bandwidth_spikes())
			{
				return 0;
			}

			return write_bandwidth_spikes_hook.invoke<int64_t>(match_data);
		}
	}

	class component final : public component_interface
	{
	public:
		void post_unpack() override
		{
			if (!game::environment::is_sp())
			{
				write_bandwidth_spikes_hook.create(0x14040C820, write_bandwidth_spikes_stub);
			}
		}
	};
}

REGISTER_COMPONENT(match_data::component)
