/* OFF AuroraOS entry point.
 * The original OFF ZIP is mounted directly from the appended package bytes.
 * No game files are extracted to the SD card at launch.
 */
#include <aurora_app.h>
#include <cstdio>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
#include <sys/stat.h>
#include <unistd.h>
#include "player.h"

namespace {
static uint32_t read_le32(const unsigned char* p) {
    return static_cast<uint32_t>(p[0]) |
        (static_cast<uint32_t>(p[1]) << 8) |
        (static_cast<uint32_t>(p[2]) << 16) |
        (static_cast<uint32_t>(p[3]) << 24);
}

static bool get_embedded_archive_offset(const char* executable, uint32_t& offset) {
    if (!executable || !*executable) return false;
    FILE* file = std::fopen(executable, "rb");
    if (!file) return false;
    if (std::fseek(file, 0, SEEK_END) != 0) {
        std::fclose(file);
        return false;
    }
    const long length = std::ftell(file);
    unsigned char footer[16];
    bool ok = length >= 16 &&
        std::fseek(file, length - 16, SEEK_SET) == 0 &&
        std::fread(footer, 1, sizeof(footer), file) == sizeof(footer) &&
        std::memcmp(footer, "OFFPK01\\0", 8) == 0;
    std::fclose(file);
    if (!ok) return false;
    offset = read_le32(footer + 8);
    const uint32_t size = read_le32(footer + 12);
    return size != 0 &&
        static_cast<uint64_t>(offset) + size == static_cast<uint64_t>(length - 16);
}
}

int main(int argc, char** argv) {
    const char* executable = app_path();
    const char* data_dir = app_dir();
    uint32_t archive_offset = 0;
    if (!executable || !data_dir || !*data_dir ||
        !get_embedded_archive_offset(executable, archive_offset)) {
        return 1;
    }

    const std::string save_dir = std::string(data_dir) + "/save";
    if (mkdir(save_dir.c_str(), 0777) != 0 && access(save_dir.c_str(), F_OK) != 0) {
        return 1;
    }

    // FileFinder's ZIP VFS mounts the archive directly from OFF.bin. The
    // namespace carries the byte offset and executable path to RootFilesystem.
    const std::string project = "offzip://" + std::to_string(archive_offset) +
        "|" + executable;

    std::vector<std::string> args;
    args.reserve(static_cast<size_t>(argc) + 4);
    for (int i = 0; i < argc; ++i) args.emplace_back(argv[i] ? argv[i] : "");
    args.emplace_back("--project-path");
    args.emplace_back(project);
    args.emplace_back("--save-path");
    args.emplace_back(save_dir);

    if (chdir(data_dir) != 0) return 1;
    Player::Init(std::move(args));
    Player::Run();
    return Player::exit_code;
}
