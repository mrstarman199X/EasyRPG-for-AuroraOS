/* OFF AuroraOS entry point: launch the original OFF project through the
 * full RPG Maker 2000/2003 engine, with the game archive embedded in OFF.bin.
 */
#include <aurora_app.h>
#include <zlib.h>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <string>
#include <utility>
#include <vector>
#include <sys/stat.h>
#include <unistd.h>

#include "player.h"

namespace {
static uint16_t le16(const unsigned char* p) {
    return static_cast<uint16_t>(p[0] | (static_cast<unsigned>(p[1]) << 8));
}
static uint32_t le32(const unsigned char* p) {
    return static_cast<uint32_t>(p[0]) |
        (static_cast<uint32_t>(p[1]) << 8) |
        (static_cast<uint32_t>(p[2]) << 16) |
        (static_cast<uint32_t>(p[3]) << 24);
}
static bool read_at(FILE* f, uint32_t offset, void* out, size_t size) {
    return std::fseek(f, static_cast<long>(offset), SEEK_SET) == 0 &&
        std::fread(out, 1, size, f) == size;
}
static bool make_dirs(const char* path) {
    char tmp[1024];
    const size_t n = std::strlen(path);
    if (!n || n >= sizeof(tmp)) return false;
    std::memcpy(tmp, path, n + 1);
    for (size_t i = 1; i < n; ++i) {
        if (tmp[i] == '/') {
            tmp[i] = 0;
            if (mkdir(tmp, 0777) != 0 && access(tmp, F_OK) != 0) return false;
            tmp[i] = '/';
        }
    }
    return true;
}
static bool safe_name(const char* name, size_t n) {
    if (n < 8 || std::memcmp(name, "OFF.fr/", 7) != 0) return false;
    if (name[n - 1] == '/' || std::memchr(name, '\\', n) ||
        std::memchr(name, ':', n) || name[0] == '/') return false;
    size_t i = 7;
    while (i < n) {
        size_t start = i;
        while (i < n && name[i] != '/') ++i;
        const size_t len = i - start;
        if ((len == 1 && name[start] == '.') ||
            (len == 2 && name[start] == '.' && name[start + 1] == '.'))
            return false;
        ++i;
    }
    return true;
}
static bool extract_entry(FILE* app, uint32_t zip_start, uint32_t zip_end,
                          uint32_t local_offset, uint16_t method,
                          uint32_t compressed_size, uint32_t plain_size,
                          uint32_t expected_crc, const char* output) {
    unsigned char local[30];
    if (local_offset > zip_end - zip_start ||
        !read_at(app, zip_start + local_offset, local, sizeof(local)) ||
        le32(local) != 0x04034b50) return false;
    const uint32_t data_offset = zip_start + local_offset + 30u +
        le16(local + 26) + le16(local + 28);
    if (data_offset > zip_end || compressed_size > zip_end - data_offset)
        return false;
    FILE* dst = std::fopen(output, "wb");
    if (!dst) return false;
    unsigned char in[4096], out[4096];
    uint32_t remaining = compressed_size;
    uint32_t written = 0;
    uLong crc = crc32(0L, Z_NULL, 0);
    bool ok = true;
    if (method == 0) {
        while (remaining) {
            const size_t take = remaining < sizeof(in) ? remaining : sizeof(in);
            if (!read_at(app, data_offset + (compressed_size - remaining), in, take) ||
                std::fwrite(in, 1, take, dst) != take) { ok = false; break; }
            crc = crc32(crc, in, static_cast<uInt>(take));
            remaining -= static_cast<uint32_t>(take);
            written += static_cast<uint32_t>(take);
        }
    } else if (method == 8) {
        z_stream stream;
        std::memset(&stream, 0, sizeof(stream));
        if (inflateInit2(&stream, -MAX_WBITS) != Z_OK) ok = false;
        int status = Z_OK;
        while (ok && status != Z_STREAM_END) {
            if (stream.avail_in == 0 && remaining) {
                const size_t take = remaining < sizeof(in) ? remaining : sizeof(in);
                if (!read_at(app, data_offset + (compressed_size - remaining), in, take)) {
                    ok = false; break;
                }
                remaining -= static_cast<uint32_t>(take);
                stream.next_in = in;
                stream.avail_in = static_cast<uInt>(take);
            }
            stream.next_out = out;
            stream.avail_out = sizeof(out);
            status = inflate(&stream, Z_NO_FLUSH);
            const size_t produced = sizeof(out) - stream.avail_out;
            if (produced) {
                if (std::fwrite(out, 1, produced, dst) != produced) { ok = false; break; }
                crc = crc32(crc, out, static_cast<uInt>(produced));
                written += static_cast<uint32_t>(produced);
            }
            if (status != Z_OK && status != Z_STREAM_END) ok = false;
            if (!remaining && stream.avail_in == 0 && status != Z_STREAM_END) ok = false;
        }
        inflateEnd(&stream);
    } else {
        ok = false;
    }
    if (std::fclose(dst) != 0) ok = false;
    if (!ok || written != plain_size || crc != expected_crc) {
        std::remove(output);
        return false;
    }
    return true;
}

static bool prepare_off_project(std::string& project) {
    const char* exe = app_path();
    const char* data = app_dir();
    if (!exe || !data || !*exe || !*data) return false;
    project = std::string(data) + "/OFF.fr";
    const std::string marker = project + "/.off-native-ready";
    if (access((project + "/RPG_RT.ldb").c_str(), F_OK) == 0 &&
        access((project + "/RPG_RT.lmt").c_str(), F_OK) == 0 &&
        access(marker.c_str(), F_OK) == 0) return true;

    FILE* app = std::fopen(exe, "rb");
    if (!app) return false;
    if (std::fseek(app, 0, SEEK_END) != 0) { std::fclose(app); return false; }
    const long file_size = std::ftell(app);
    unsigned char footer[16];
    if (file_size < 16 || !read_at(app, static_cast<uint32_t>(file_size - 16),
                                   footer, sizeof(footer)) ||
        std::memcmp(footer, "OFFPK01", 7) != 0 || footer[7] != 0) {
        std::fclose(app); return false;
    }
    const uint32_t zip_start = le32(footer + 8);
    const uint32_t zip_size = le32(footer + 12);
    const uint64_t zip_end64 = static_cast<uint64_t>(zip_start) + zip_size;
    if (!zip_size || zip_end64 != static_cast<uint64_t>(file_size - 16)) {
        std::fclose(app); return false;
    }
    const uint32_t zip_end = static_cast<uint32_t>(zip_end64);

    unsigned char eocd[22];
    uint32_t eocd_pos = zip_end >= 22 ? zip_end - 22 : 0;
    const uint32_t min_pos = zip_end > 65557 ? zip_end - 65557 : zip_start;
    bool found = false;
    while (eocd_pos >= min_pos) {
        if (read_at(app, eocd_pos, eocd, sizeof(eocd)) &&
            le32(eocd) == 0x06054b50 &&
            static_cast<uint64_t>(eocd_pos) + 22 + le16(eocd + 20) <= zip_end) {
            found = true; break;
        }
        if (eocd_pos == 0) break;
        --eocd_pos;
    }
    if (!found) { std::fclose(app); return false; }
    const uint16_t entries = le16(eocd + 10);
    const uint32_t central_size = le32(eocd + 12);
    const uint32_t central_offset = le32(eocd + 16);
    if (static_cast<uint64_t>(zip_start) + central_offset + central_size > eocd_pos) {
        std::fclose(app); return false;
    }
    if (mkdir(project.c_str(), 0777) != 0 && access(project.c_str(), F_OK) != 0) {
        std::fclose(app); return false;
    }

    uint32_t pos = zip_start + central_offset;
    bool ok = true;
    for (uint16_t i = 0; i < entries && ok; ++i) {
        unsigned char central[46];
        if (!read_at(app, pos, central, sizeof(central)) ||
            le32(central) != 0x02014b50) { ok = false; break; }
        const uint16_t name_len = le16(central + 28);
        const uint16_t extra_len = le16(central + 30);
        const uint16_t comment_len = le16(central + 32);
        char name[512];
        if (!name_len || name_len >= sizeof(name) ||
            !read_at(app, pos + 46, name, name_len)) { ok = false; break; }
        name[name_len] = 0;
        const uint32_t next = pos + 46u + name_len + extra_len + comment_len;
        if (next > zip_start + central_offset + central_size) { ok = false; break; }
        pos = next;
        if (!safe_name(name, name_len)) continue;
        const char* relative = name + 7;
        char output[1024];
        if (std::snprintf(output, sizeof(output), "%s/%s", project.c_str(), relative)
            >= static_cast<int>(sizeof(output))) { ok = false; break; }
        if (!make_dirs(output)) { ok = false; break; }
        if (!extract_entry(app, zip_start, zip_end, le32(central + 42),
                           le16(central + 10), le32(central + 20),
                           le32(central + 24), le32(central + 16), output)) {
            ok = false; break;
        }
    }
    std::fclose(app);
    if (!ok || access((project + "/RPG_RT.ldb").c_str(), F_OK) != 0 ||
        access((project + "/RPG_RT.lmt").c_str(), F_OK) != 0) return false;
    FILE* ready = std::fopen(marker.c_str(), "wb");
    if (!ready) return false;
    std::fwrite("OFFNATIVE1", 1, 10, ready);
    std::fclose(ready);
    return true;
}
} // namespace

int main(int argc, char** argv) {
    std::string project;
    if (!prepare_off_project(project)) return 1;

    std::vector<std::string> args;
    args.reserve(static_cast<size_t>(argc) + 2);
    for (int i = 0; i < argc; ++i) args.emplace_back(argv[i] ? argv[i] : "");
    args.emplace_back("--project-path");
    args.emplace_back(project);

    if (chdir(project.c_str()) != 0) return 1;
    Player::Init(std::move(args));
    Player::Run();
    return Player::exit_code;
}
