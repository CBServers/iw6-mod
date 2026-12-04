#include <std_include.hpp>
#include "game/game.hpp"

#include "game_module.hpp"
#include "localization.hpp"

#include <utils/io.hpp>
#include <utils/string.hpp>

namespace localization
{
	namespace
	{
		std::string read_language_file()
		{
			std::string data;
			if (!utils::io::read_file(game_module::get_host_module().get_folder() + "/localization.txt", &data))
			{
				return {};
			}

			if (utils::string::starts_with(data, "\xEF\xBB\xBF"))
			{
				data.erase(0, 3);
			}

			auto line = data.substr(0, data.find_first_of("\r\n"));
			line.erase(line.find_last_not_of(" \t") + 1);
			line.erase(0, line.find_first_not_of(" \t"));
			return line;
		}

		std::optional<int> resolve_language(const std::string& name)
		{
			if (name.empty())
			{
				return {};
			}

			int index{};
			if (game::SEH_GetLanguageIndexForName(name.data(), &index))
			{
				return index;
			}

			// Older format from the first version of this feature: a bare loc_language id
			if (name.size() <= 2 && std::ranges::all_of(name, [](const unsigned char c) { return std::isdigit(c); }))
			{
				return std::stoi(name);
			}

			return {};
		}
	}

	std::optional<int> get_language_index()
	{
		static const auto index = resolve_language(read_language_file());
		return index;
	}

	const char* get_language_name()
	{
		const auto index = get_language_index();
		return index ? game::SEH_GetLanguageName(*index) : "english";
	}
}
