// The Obelisk Steam depot keeps the executable one directory below the data root.
#include "game.h"

const RtGame rt_game = {
    .name = "Scrap Mechanic",
    .exe = "Release/ScrapMechanic.exe",
    .win_dir = "C:\\Games\\Scrap Mechanic",
    .data_name = "scrapmechanic-recomp",
    .log_name = "ScrapMechanic-recomp",
    .env_prefix = "SCRAPMECHANIC",
    .steam_folder = "Scrap Mechanic",
    .steam_app_id = 387990,
    .steam_require_ownership = 1,
    .check_game_files = 1,
    .relaunch_prefix = "ScrapMechanic",
    .computer_name = "MAC",
    .windows_env = 1,
    // The game hides the pointer using SetCursor(NULL) and recenters it
    // during mouse look. Keep those warps virtual until focus returns to UI.
    .win32_cursors = 1,
    .virtual_cursor = 1,
    .guest_cwd = 1,
    .exit_thread_signals_handle = 1,
    .decommit_within_host_pages = 1,
    .restyle_on_resize = 1,
};
