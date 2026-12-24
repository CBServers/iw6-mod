#include <std_include.hpp>
#include "loader/component_loader.hpp"
#include "game/game.hpp"

#include "command.hpp"
#include "console.hpp"
#include "discord.hpp"
#include "nat.hpp"
#include "network.hpp"
#include "party.hpp"
#include "scheduler.hpp"

#include "game/ui_scripting/execution.hpp"
#include "ui_scripting.hpp"

#include <utils/cryptography.hpp>
#include <utils/string.hpp>

#include <discord_rpc.h>

#include <atomic>
#include <optional>

namespace discord
{
	namespace
	{
		constexpr auto* JOIN_SECRET_PREFIX = "iw6:1:";

		DiscordRichPresence discord_presence;

		// Invite-driven joins wait here until the game is ready to act on a connect.
		std::mutex pending_route_mutex;

		struct pending_join
		{
			std::string token;
			std::string address;
			bool play_online_pressed{};
			std::optional<std::chrono::steady_clock::time_point> deadline{}; // armed once the menus are up
			std::optional<std::chrono::steady_clock::time_point> idle_since{}; // main menu open, no sign-in running
		};

		std::optional<pending_join> pending_route;

		constexpr auto PLAY_ONLINE_COMMAND = "cb_play_online";
		constexpr auto JOIN_ONLINE_TIMEOUT = 3min;
		constexpr auto MENU_SETTLE_TIME = 1s;
		constexpr auto MENU_CANCELLED_TIME = 5s;

		// Set once the engine reaches the menu; connect/network are live only after this.
		std::atomic_bool game_initialized{false};

		// Launcher-ownership handoff. wire_* is set from the IPC IO thread; the rest is main-thread only.
		constexpr auto OWNERSHIP_RELEASE_GRACE = 5s;
		std::atomic_bool wire_launcher_owns{false};
		bool effective_launcher_owns = false; // native RPC stays silent while true
		bool release_pending = false;
		std::chrono::steady_clock::time_point release_deadline{};

		std::string truncate(const std::string& value, const size_t max_length)
		{
			return value.size() <= max_length ? value : value.substr(0, max_length);
		}

		std::string strip_colors(const std::string& value)
		{
			std::string stripped(value.size() + 1, '\0');
			utils::string::strip(value.data(), stripped.data(), stripped.size());
			stripped.resize(std::strlen(stripped.data()));
			return stripped;
		}

		// Splits "ip:port" into its parts.
		bool split_address(const std::string& address, std::string& ip, int& port)
		{
			const auto sep = address.rfind(':');
			if (sep == std::string::npos)
			{
				return false;
			}

			ip = address.substr(0, sep);
			port = atoi(address.substr(sep + 1).data());
			return !ip.empty() && port > 0;
		}

		std::string get_join_address()
		{
			if (!game::CL_IsCgameInitialized())
			{
				return {};
			}

			// Host: our reachable endpoint, paired with a real token to hole-punch.
			if (auto endpoint = nat::get_host_endpoint(); !endpoint.empty())
			{
				return endpoint;
			}

			// Client on a public dedi: advertise it (token "-"); the name check rejects stale/private connection state.
			if (!party::get_public_server_name().empty())
			{
				return network::address_to_string(party::get_target());
			}

			return {};
		}

		// Identity of the match we're in, derived so the host and every joiner land on the same value.
		// Private matches key on the punch token, public dedis on the address all clients already agree
		// on. The joined token precedes the address so a punched host is never mistaken for a dedi.
		std::string get_match_id()
		{
			if (!game::CL_IsCgameInitialized())
			{
				return {};
			}

			std::string key;
			// Hosted token, not the active one: identity has to survive a close to friends.
			if (const auto host_token = nat::hosted_session_token(); !host_token.empty())
			{
				key = "t:" + host_token;
			}
			else if (const auto token = nat::joined_session_token(); !token.empty())
			{
				key = "t:" + token;
			}
			else if (!party::get_public_server_name().empty())
			{
				key = "a:" + network::address_to_string(party::get_target());
			}
			else
			{
				return {};
			}

			return utils::string::va("%08X", utils::cryptography::jenkins_one_at_a_time::compute(key));
		}

		std::string make_join_secret(const std::string& address)
		{
			if (address.empty())
			{
				return {};
			}

			// "iw6:1:<token>:<ip>:<port>"; token "-" means direct-only (no punch).
			const auto token = nat::current_token();
			const auto token_field = token.empty() ? std::string("-") : token;

			const auto secret = std::string(JOIN_SECRET_PREFIX) + token_field + ":" + address;
			if (secret.size() >= 128)
			{
				return {};
			}

			return secret;
		}

		bool parse_join_secret(const std::string& secret, std::string& token, std::string& address)
		{
			if (!utils::string::starts_with(secret, JOIN_SECRET_PREFIX))
			{
				return false;
			}

			// "<token>:<ip>:<port>"
			const auto raw = secret.substr(std::strlen(JOIN_SECRET_PREFIX));
			const auto sep = raw.find(':');
			if (sep == std::string::npos)
			{
				return false;
			}

			token = raw.substr(0, sep);

			const auto raw_address = raw.substr(sep + 1);
			const auto parsed = network::address_from_string(raw_address);
			if (!network::is_connectable_address(parsed))
			{
				return false;
			}

			address = network::address_to_string(parsed);
			return true;
		}

		// Route a structured join: token "-"/empty => direct connect, else NAT punch. Main pipeline only.
		void route_join(const std::string& token, const std::string& address)
		{
			if (token.empty() || token == "-")
			{
				// party::connect directly; skips a command-buffer round trip.
				const auto target = network::address_from_string(address);
				if (network::is_connectable_address(target))
				{
					party::connect(target);
				}
				else
				{
					console::error("Discord: invalid join address\n");
				}
				return;
			}

			// Hole-punch toward the host; falls back to `address` (port-forward/VPN).
			nat::begin_join(token, address);
		}

		// True once the game can act on a connect; routing one before this (cold-launch mid-load) crashes.
		bool join_ready()
		{
			// SP can't join MP sessions, and Live_SyncOnlineDataFlags is MP-only.
			if (game::environment::is_sp())
			{
				return false;
			}

			return game_initialized.load() && game::Live_SyncOnlineDataFlags(0) == 0;
		}

		bool is_menu_open(const char* name)
		{
			return game::Menu_IsMenuOpenAndVisible(0, name);
		}

		bool is_idle_at_main_menu()
		{
			return is_menu_open("mp_main_menu") && !is_menu_open("popup_connecting") && !is_menu_open("error_popmenu");
		}

		// At the main menu the online data never loads: that needs "onlinegame", which Play Online turns on.
		void bring_pending_join_online()
		{
			if (!game::environment::is_mp() || !ui_scripting::lui_running() || !game::Sys_IsDatabaseReady2()
				|| game::CL_IsCgameInitialized())
			{
				return;
			}

			std::unique_lock<std::mutex> lock(pending_route_mutex);
			if (!pending_route)
			{
				return;
			}

			auto& join = *pending_route;
			const auto now = std::chrono::steady_clock::now();
			if (!join.deadline)
			{
				join.deadline = now + JOIN_ONLINE_TIMEOUT;
			}

			if (now >= *join.deadline)
			{
				console::error("Join timed out waiting for online play (flags 0x%X)\n", game::Live_SyncOnlineDataFlags(0));
				pending_route.reset();
				lock.unlock();

				// Outside the frame's error trap, so no Com_Error here.
				game::Com_SetErrorMessage("The game took too long to go online, so the join was cancelled. Press Join again.",
					"MENU_ERROR");
				game::LUI_OpenMenu(0, "error_popmenu", 1, 0, 0);
				return;
			}

			if (!is_idle_at_main_menu())
			{
				join.idle_since.reset();
				return;
			}

			if (!join.idle_since)
			{
				join.idle_since = now;
			}

			const auto idle = now - *join.idle_since;
			if (join.play_online_pressed)
			{
				// Back here after the press: the player cancelled the sign-in, or it failed with its own error.
				if (idle >= MENU_CANCELLED_TIME)
				{
					console::info("Join dropped: online play was cancelled\n");
					pending_route.reset();
				}
				return;
			}

			// Bit 0 is set until Steam is signed in; pressing before that only opens an error.
			if (idle >= MENU_SETTLE_TIME && (game::Live_SyncOnlineDataFlags(0) & 1) == 0)
			{
				join.play_online_pressed = true;
				join.idle_since.reset();
				command::execute(PLAY_ONLINE_COMMAND); // through the command buffer, inside the frame's error trap
			}
		}

		// Drains an invite-driven join, but only once join_ready().
		void process_pending_route()
		{
			if (!join_ready())
			{
				bring_pending_join_online();
				return;
			}

			std::optional<pending_join> route;
			{
				std::lock_guard<std::mutex> lock(pending_route_mutex);
				route = std::move(pending_route);
				pending_route.reset();
			}

			if (route)
			{
				route_join(route->token, route->address);
			}
		}

		void join_game(const char* join_secret)
		{
			if (!join_secret || !join_secret[0])
			{
				return;
			}

			std::string token;
			std::string address;
			if (!parse_join_secret(join_secret, token, address))
			{
				// Legacy/raw-address invite (pre-token secrets were just "ip:port").
				const auto parsed = network::address_from_string(join_secret);
				if (!network::is_connectable_address(parsed))
				{
					console::error("Discord: invalid join secret\n");
					return;
				}

				token = "-";
				address = network::address_to_string(parsed);
			}

			// Queue like launcher joins; process_pending_route routes once join_ready().
			queue_join(token, address);
		}

		// Drives the native<->silent handoff, debounced on release so a launcher restart doesn't flicker.
		void ownership_tick()
		{
			if (wire_launcher_owns.load())
			{
				release_pending = false;
				if (!effective_launcher_owns)
				{
					effective_launcher_owns = true;
					Discord_ClearPresence(); // clear once on entry; keep the connection initialized
				}
				return;
			}

			if (!effective_launcher_owns)
			{
				return;
			}

			const auto now = std::chrono::steady_clock::now();
			if (!release_pending)
			{
				release_pending = true;
				release_deadline = now + OWNERSHIP_RELEASE_GRACE;
				return;
			}

			if (now >= release_deadline)
			{
				effective_launcher_owns = false; // native RPC resumes on the next update_discord tick
				release_pending = false;
			}
		}

		void update_discord()
		{
			if (effective_launcher_owns)
			{
				return; // launcher owns presence; stay silent but connected
			}

			std::string join_secret_storage;
			std::string party_id_storage;

			if (!game::CL_IsCgameInitialized())
			{
				discord_presence.details = game::environment::is_sp() ? "Singleplayer" : "Multiplayer";
				discord_presence.state = "Main Menu";

				discord_presence.partySize = 0;
				discord_presence.partyMax = 0;
				discord_presence.partyId = nullptr;
				discord_presence.joinSecret = nullptr;
				discord_presence.partyPrivacy = 0;

				discord_presence.startTimestamp = 0;
			}
			else
			{
				if (game::environment::is_sp()) return;

				const auto* gametype = game::UI_LocalizeGametype(game::Dvar_FindVar("ui_gametype")->current.string);
				const auto* map = game::UI_LocalizeMapname(game::Dvar_FindVar("ui_mapname")->current.string);

				discord_presence.details = utils::string::va("%s on %s", gametype, map);

				discord_presence.partySize = game::mp::cgArray->snap != nullptr
					? game::mp::cgArray->snap->numClients
					: 1;

				if (game::Dvar_GetBool("xblive_privatematch"))
				{
					discord_presence.state = "Private Match";
					discord_presence.partyMax = game::Dvar_GetInt("sv_maxclients");
				}
				else
				{
					auto* host_name = reinterpret_cast<char*>(0x14187EBC4);
					utils::string::strip(host_name, host_name, std::strlen(host_name) + 1);

					discord_presence.state = host_name;
					discord_presence.partyMax = party::server_client_count();
				}

				// Join secret: an open private match (hole-punch) OR a directly reachable server.
				const auto join_address = get_join_address();
				join_secret_storage = make_join_secret(join_address);

				if (!join_secret_storage.empty())
				{
					static const auto nonce = utils::cryptography::random::get_integer();
					std::hash<std::string> hash_fn;
					party_id_storage = utils::string::va("%zu", hash_fn(join_address) ^ nonce);

					discord_presence.partyId = party_id_storage.data();
					discord_presence.joinSecret = join_secret_storage.data();
					discord_presence.partyPrivacy = DISCORD_PARTY_PUBLIC;
				}
				else
				{
					discord_presence.partyId = nullptr;
					discord_presence.joinSecret = nullptr;
					discord_presence.partyPrivacy = 0;
				}

				if (!discord_presence.startTimestamp)
				{
					discord_presence.startTimestamp = std::chrono::duration_cast<std::chrono::seconds>(
						std::chrono::system_clock::now().time_since_epoch()).count();
				}
			}

			discord_presence.largeImageKey = "main_logo";
			Discord_UpdatePresence(&discord_presence);
		}
	}

	presence_state get_presence_state()
	{
		presence_state state{};
		state.in_game = game::CL_IsCgameInitialized();
		if (!state.in_game)
		{
			return state; // menu => empty map
		}

		// SP: Com_GetCurrentCoDPlayMode/UI_Localize*/cgArray are MP-only symbols (null in SP).
		if (game::environment::is_sp())
		{
			state.mode = "sp";
			// ui_mapname is MP-only; the engine's mapname dvar holds the SP level.
			const auto* sp_map = game::Dvar_FindVar("mapname");
			state.mapname = sp_map && sp_map->current.string ? sp_map->current.string : std::string{};
			state.map_display = truncate(strip_colors(state.mapname), 128);
			return state;
		}

		const auto* mapname_dvar = game::Dvar_FindVar("ui_mapname");
		const std::string mapname = mapname_dvar ? mapname_dvar->current.string : std::string{};
		state.mapname = mapname;

		const auto* gametype_dvar = game::Dvar_FindVar("ui_gametype");
		const std::string gametype = gametype_dvar ? gametype_dvar->current.string : std::string{};

		const auto mode = game::Com_GetCurrentCoDPlayMode();
		state.mode = mode == game::CODPLAYMODE_ALIENS ? "ext" : "mp";

		state.map_display = mapname.empty()
			                    ? std::string{}
			                    : truncate(strip_colors(game::UI_LocalizeMapname(mapname.data())), 128);
		state.gametype = gametype.empty()
			                 ? std::string{}
			                 : truncate(strip_colors(game::UI_LocalizeGametype(gametype.data())), 128);
		state.gametype_raw = truncate(gametype, 64);
		state.server_name = truncate(strip_colors(party::get_public_server_name()), 128);
		state.openable = nat::can_open_to_friends();

		const auto max_clients = game::Dvar_GetInt("sv_maxclients");
		if (max_clients > 0)
		{
			auto players = game::mp::cgArray->snap != nullptr ? game::mp::cgArray->snap->numClients : 1;
			if (players < 1)
			{
				players = 1;
			}
			state.players = players;
			state.max_players = max_clients;
		}

		state.match_id = get_match_id();

		return state;
	}

	std::optional<join_transport> get_join_transport()
	{
		const auto address = get_join_address();
		if (address.empty())
		{
			return std::nullopt;
		}

		const auto token = nat::current_token();

		join_transport transport{};
		if (token.empty())
		{
			// Directly reachable public server: advertise it as a direct connect.
			if (!split_address(address, transport.ip, transport.port))
			{
				return std::nullopt;
			}
			transport.is_nat = false;
			return transport;
		}

		// Hosting: NAT punch with the reachable endpoint as fallback.
		transport.is_nat = true;
		transport.token = token;
		nat::get_rendezvous(transport.rendezvous_host, transport.rendezvous_port);
		split_address(address, transport.fallback_ip, transport.fallback_port);
		return transport;
	}

	void queue_join(const std::string& token, const std::string& address)
	{
		std::lock_guard<std::mutex> lock(pending_route_mutex);
		pending_route = pending_join{token, address};
	}

	void set_launcher_presence_owner(const bool launcher_owns)
	{
		wire_launcher_owns.store(launcher_owns);
	}

	class component final : public component_interface
	{
	public:
		void post_load() override
		{
			if (game::environment::is_dedi())
			{
				return;
			}

			DiscordEventHandlers handlers;
			ZeroMemory(&handlers, sizeof(handlers));
			handlers.ready = ready;
			handlers.errored = errored;
			handlers.disconnected = errored;
			handlers.joinGame = join_game;
			handlers.spectateGame = nullptr;
			handlers.joinRequest = nullptr;

			Discord_Initialize("1116670204148195428", &handlers, 1, nullptr);

			scheduler::on_game_initialized([]
			{
				game_initialized = true;
			}, scheduler::pipeline::main);

			if (game::environment::is_mp())
			{
				scheduler::once([]
				{
					command::add(PLAY_ONLINE_COMMAND, []
					{
						if (is_idle_at_main_menu())
						{
							console::info("Pressing Play Online for a pending join\n");
							ui_scripting::press_play_online();
						}
					});
				}, scheduler::pipeline::main);
			}

			scheduler::loop(update_discord, scheduler::pipeline::main, 2s);

			// Callbacks and join routing drive the NAT punch and game socket; main thread only.
			scheduler::loop([]
			{
				ownership_tick();
				Discord_RunCallbacks();
				process_pending_route();
			}, scheduler::pipeline::main, 250ms);

			initialized_ = true;
		}

		void pre_destroy() override
		{
			if (!initialized_)
			{
				return;
			}

			Discord_Shutdown();
		}

	private:
		bool initialized_ = false;

		static void ready(const DiscordUser* /*request*/)
		{
			ZeroMemory(&discord_presence, sizeof(discord_presence));

			discord_presence.instance = 1;

			// Don't prime a card while the launcher owns presence (e.g. a Discord reconnect mid-session).
			if (!effective_launcher_owns)
			{
				Discord_UpdatePresence(&discord_presence);
			}
		}

		static void errored(const int error_code, const char* message)
		{
			console::error("Discord: (%i) %s\n", error_code, message);
		}
	};
}

#ifndef DEV_BUILD
REGISTER_COMPONENT(discord::component)
#endif
