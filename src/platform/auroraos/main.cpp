/* AuroraOS C-SDK entry point for EasyRPG Player. */
#include <aurora_app.h>
#include <string>
#include <utility>
#include <vector>
#include <unistd.h>

#include "player.h"

int main(int argc, char** argv) {
    std::vector<std::string> args;
    args.reserve(static_cast<size_t>(argc) + 2);
    for (int i = 0; i < argc; ++i) args.emplace_back(argv[i] ? argv[i] : "");

    // Each AuroraOS app has a private writable data directory. Keep the game
    // project there so saves and game data stay together.
    args.emplace_back("--project-path");
    args.emplace_back(app_dir());

    if (chdir(app_dir()) != 0) return 1;
    Player::Init(std::move(args));
    Player::Run();
    return Player::exit_code;
}
