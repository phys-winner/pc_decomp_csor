/* Player-started loose-DDS conversion for Cryostasis. UTX3 keeps the original
 * blocks beside each encoded mip so renderer misses remain lossless. */
#include "texconv.h"
#include "ut3tx.h"
#include <algorithm>
#include <atomic>
#include <cerrno>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <fstream>
#include <map>
#include <deque>
#include <memory>
#include <mutex>
#include <condition_variable>
#include <thread>
#include <chrono>
#include <sstream>
#include <stdexcept>
#include <string>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>
#include <vector>
#ifndef TEXCONV_CLI
#include <jni.h>
#include <android/log.h>
#endif

namespace {
struct FileInfo { std::string path, relative; uint64_t size; uint32_t fourcc; int64_t mtime; };
struct WalkStats { uint64_t dirs = 0, textures = 0; int64_t walk_ms = 0, check_ms = 0; };
struct SourceRecord { uint64_t pack_size = 0, index_offset = 0, count = 0, bytes = 0, hash = 0; int64_t mtime = 0; uint32_t mask = 0, textures = 0; };
struct Progress { std::atomic<int> state{TEXCONV_IDLE}; std::atomic<int64_t> done{0}, total{0}, bytes_done{0}, bytes_total{0}; };
std::atomic<bool> cancelled{false};
Progress progress;
std::mutex operation_lock, message_lock;
std::string last_message;
tvtx_crc_tables crc_tables{};
uint64_t level_raw_bytes(const tvtx_dds &d, uint32_t w, uint32_t h);

void message(const std::string &s) { std::lock_guard<std::mutex> g(message_lock); last_message = s; }
void fail(const std::string &s) { message(s); progress.state = TEXCONV_FAILED; }
bool is_dir(const std::string &p) { struct stat s{}; return !stat(p.c_str(), &s) && S_ISDIR(s.st_mode); }
std::string lower(std::string s) { for (char &c : s) c = (char)tolower((unsigned char)c); return s; }
std::string find_child(const std::string &parent, const char *name)
{
    std::string exact = parent + "/" + name;
    if (is_dir(exact)) return exact;
    DIR *d = opendir(parent.c_str());
    if (!d) return exact;
    std::string want = lower(name), found;
    while (dirent *e = readdir(d)) if (lower(e->d_name) == want) {
        std::string p = parent + "/" + e->d_name;
        if (is_dir(p)) { found = p; break; }
    }
    closedir(d);
    return found.empty() ? exact : found;
}
std::vector<FileInfo> find_dds(const std::string &game, uint64_t &bytes, WalkStats *stats = nullptr)
{
    std::string data = find_child(game, "Data");
    if (!is_dir(data)) throw std::runtime_error("The selected game folder has no Data directory");
    auto started = std::chrono::steady_clock::now();
    std::mutex lock;
    std::condition_variable ready;
    std::deque<std::string> queue{data};
    size_t active = 0;
    bool finished = false;
    std::string error;
    std::vector<FileInfo> found;
    uint64_t dirs = 0;
    unsigned workers = std::min(8u, std::max(1u, std::thread::hardware_concurrency()));
    std::vector<std::thread> pool;
    for (unsigned wi = 0; wi < workers; ++wi) pool.emplace_back([&] {
        for (;;) {
            std::string dir;
            {
                std::unique_lock<std::mutex> guard(lock);
                ready.wait(guard, [&] { return finished || !queue.empty(); });
                if (finished) return;
                dir = std::move(queue.front()); queue.pop_front(); ++active; ++dirs;
            }
            int directory_fd = open(dir.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW);
            DIR *stream = directory_fd < 0 ? nullptr : fdopendir(directory_fd);
            if (!stream) {
                if (directory_fd >= 0) close(directory_fd);
                std::lock_guard<std::mutex> guard(lock);
                if (error.empty()) error = "Cannot read " + dir;
            } else {
                int parent = dirfd(stream);
                while (dirent *entry = readdir(stream)) {
                    if (!strcmp(entry->d_name, ".") || !strcmp(entry->d_name, "..")) continue;
                    unsigned char type = entry->d_type;
                    struct stat st{};
                    bool unknown = type == DT_UNKNOWN;
                    if (unknown) {
                        if (fstatat(parent, entry->d_name, &st, AT_SYMLINK_NOFOLLOW)) continue;
                        if (S_ISLNK(st.st_mode)) continue;
                        type = S_ISDIR(st.st_mode) ? DT_DIR : S_ISREG(st.st_mode) ? DT_REG : DT_UNKNOWN;
                    }
                    if (type == DT_DIR) {
                        std::lock_guard<std::mutex> guard(lock);
                        queue.push_back(dir + "/" + entry->d_name); ready.notify_one();
                        continue;
                    }
                    if (type != DT_REG || entry->d_name[0] == '.') continue;
                    std::string name = lower(entry->d_name);
                    if (name.size() <= 4 || name.compare(name.size() - 4, 4, ".dds")) continue;
                    int fd = openat(parent, entry->d_name, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
                    if (fd < 0) continue;
                    uint8_t header[128]; size_t at = 0;
                    while (at < sizeof header) {
                        ssize_t n = pread(fd, header + at, sizeof header - at, (off_t)at);
                        if (n < 0 && errno == EINTR) continue;
                        if (n <= 0) break;
                        at += (size_t)n;
                    }
                    if (fstat(fd, &st)) { close(fd); continue; }
                    close(fd);
                    if (at != sizeof header || st.st_size < 128) continue;
                    tvtx_dds d{};
                    if (!tvtx_dds_bytes(header, (uint64_t)st.st_size, &d) ||
                        (d.fourcc != 0x31545844u && d.fourcc != 0x33545844u && d.fourcc != 0x35545844u)) continue;
                    std::string path = dir + "/" + entry->d_name;
                    std::string relative = path.compare(0, data.size() + 1, data + "/") == 0 ? path.substr(data.size() + 1) : path;
                    FileInfo f{path, lower(relative), (uint64_t)st.st_size, d.fourcc, (int64_t)st.st_mtime};
                    std::lock_guard<std::mutex> guard(lock); found.push_back(std::move(f));
                }
                closedir(stream);
            }
            {
                std::lock_guard<std::mutex> guard(lock);
                --active;
                if (queue.empty() && active == 0) finished = true;
                ready.notify_all();
            }
        }
    });
    ready.notify_all();
    for (auto &thread : pool) thread.join();
    if (!error.empty()) throw std::runtime_error(error);
    std::sort(found.begin(), found.end(), [](const FileInfo &a, const FileInfo &b) {
        if (a.relative != b.relative) return a.relative < b.relative;
        if (a.size != b.size) return a.size < b.size;
        if (a.fourcc != b.fourcc) return a.fourcc < b.fourcc;
        return a.path < b.path;
    });
    for (const FileInfo &file : found) bytes += file.size;
    if (stats) {
        stats->dirs = dirs;
        stats->walk_ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - started).count();
    }
    return found;
}
bool read_header(const FileInfo &f, uint8_t header[128])
{
    int fd = open(f.path.c_str(), O_RDONLY | O_CLOEXEC);
    if (fd < 0) return false;
    size_t at = 0;
    while (at < 128) {
        ssize_t n = pread(fd, header + at, 128 - at, (off_t)at);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) { close(fd); return false; }
        at += (size_t)n;
    }
    close(fd); return true;
}
std::vector<uint8_t> read_file(const FileInfo &f)
{
    if (f.size > (512ull << 20)) throw std::runtime_error("DDS is too large: " + f.path);
    int fd = open(f.path.c_str(), O_RDONLY | O_CLOEXEC);
    if (fd < 0) throw std::runtime_error("Cannot open " + f.path + ": " + strerror(errno));
    std::vector<uint8_t> b((size_t)f.size);
    size_t at = 0;
    while (at < b.size()) {
        ssize_t n = read(fd, b.data() + at, b.size() - at);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) { close(fd); throw std::runtime_error("Cannot read " + f.path); }
        at += (size_t)n;
    }
    close(fd);
    return b;
}
std::string pack_path(const std::string &cache) { return cache + "/Data/port-textures.tvt"; }
bool valid_pack(const std::string &path, tvtx_header &h, uint64_t &size)
{
    int fd = open(path.c_str(), O_RDONLY | O_CLOEXEC);
    if (fd < 0) return false;
    struct stat st{};
    bool ok = !fstat(fd, &st) && st.st_size >= (off_t)sizeof h;
    if (ok) {
        size = (uint64_t)st.st_size;
        ok = pread(fd, &h, sizeof h, 0) == (ssize_t)sizeof h && h.magic == TVTX_MAGIC && h.version == TVTX_VERSION &&
             (h.family == TVTX_ETC2 || h.family == TVTX_ASTC) && h.index_offset >= sizeof h && h.index_offset <= size &&
             h.count <= (size - h.index_offset) / sizeof(utx_entry);
    }
    close(fd);
    return ok;
}
std::string record_path(const std::string &root) { return root + "/Data/port-textures.src"; }
uint64_t source_hash(const std::vector<FileInfo> &files)
{
    uint64_t hash = 1469598103934665603ull;
    auto byte = [&](uint8_t b) { hash = (hash ^ b) * 1099511628211ull; };
    for (const FileInfo &f : files) {
        for (unsigned char c : f.relative) byte(c);
        byte(0);
        for (int i = 0; i < 8; ++i) byte((uint8_t)(f.size >> (i * 8)));
        for (int i = 0; i < 4; ++i) byte((uint8_t)(f.fourcc >> (i * 8)));
    }
    return hash;
}
uint32_t source_bit(uint32_t fourcc) { return fourcc == 0x31545844u ? 1u : fourcc == 0x33545844u ? 2u : 4u; }
uint32_t source_mask(const std::vector<FileInfo> &files)
{
    uint32_t mask = 0;
    for (const FileInfo &f : files) mask |= source_bit(f.fourcc);
    return mask;
}
bool record_fits(const SourceRecord &r, const tvtx_header &h, uint64_t pack_size)
{ return r.pack_size == pack_size && r.index_offset == h.index_offset && r.count == h.count; }
bool read_record(const std::string &path, SourceRecord &r)
{
    std::ifstream in(path);
    std::string key, value;
    if (!in) return false;
    while (std::getline(in, key, '=')) {
        if (!std::getline(in, value)) break;
        char *end = nullptr; unsigned long long v = strtoull(value.c_str(), &end, 10);
        if (!end || *end) continue;
        if (key == "version" && v != 1) return false;
        if (key == "pack_size") r.pack_size = v;
        else if (key == "index_offset") r.index_offset = v;
        else if (key == "count") r.count = v;
        else if (key == "mask") r.mask = (uint32_t)v;
        else if (key == "textures") r.textures = (uint32_t)v;
        else if (key == "bytes") r.bytes = v;
        else if (key == "hash") r.hash = v;
        else if (key == "mtime") r.mtime = (int64_t)v;
    }
    return r.pack_size && r.index_offset && r.count && r.mask <= 7;
}
bool write_record(const std::string &path, const SourceRecord &r)
{
    std::string part = path + ".part";
    int fd = open(part.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
    if (fd < 0) return false;
    char text[256];
    int n = snprintf(text, sizeof text, "version=1\npack_size=%llu\nindex_offset=%llu\ncount=%llu\nmask=%u\ntextures=%u\nbytes=%llu\nhash=%llu\nmtime=%lld\n",
        (unsigned long long)r.pack_size, (unsigned long long)r.index_offset, (unsigned long long)r.count, r.mask, r.textures,
        (unsigned long long)r.bytes, (unsigned long long)r.hash, (long long)r.mtime);
    bool ok = n > 0 && (size_t)n < sizeof text && write(fd, text, (size_t)n) == n && !fsync(fd);
    if (close(fd)) ok = false;
    if (ok) ok = rename(part.c_str(), path.c_str()) == 0;
    if (!ok) unlink(part.c_str());
    return ok;
}
bool pack_has_key_fd(int fd, const tvtx_header &h, uint64_t key, const tvtx_dds &d)
{
    uint32_t lo = 0, hi = h.count;
    while (lo < hi) {
        uint32_t mid = lo + (hi - lo) / 2;
        utx_entry e{};
        if (pread(fd, &e, sizeof e, (off_t)(h.index_offset + (uint64_t)mid * sizeof e)) != (ssize_t)sizeof e) return false;
        if (e.key < key) lo = mid + 1; else hi = mid;
    }
    bool found = false;
    if (lo < h.count) {
        utx_entry e{};
        if (pread(fd, &e, sizeof e, (off_t)(h.index_offset + (uint64_t)lo * sizeof e)) == (ssize_t)sizeof e)
            found = e.key == key && e.dxt == (uint16_t)(d.fourcc >> 24);
    }
    return found;
}
bool pack_has_key(const std::string &path, const tvtx_header &h, uint64_t key, const tvtx_dds &d)
{
    int fd = open(path.c_str(), O_RDONLY | O_CLOEXEC);
    if (fd < 0) return false;
    bool found = pack_has_key_fd(fd, h, key, d);
    close(fd); return found;
}
bool texture_key(const FileInfo &f, uint64_t &key, tvtx_dds &d)
{
    int fd = open(f.path.c_str(), O_RDONLY | O_CLOEXEC);
    if (fd < 0) return false;
    uint8_t header[128];
    bool ok = pread(fd, header, sizeof header, 0) == (ssize_t)sizeof header && tvtx_dds_bytes(header, f.size, &d);
    uint32_t w = d.width, h = d.height;
    uint64_t bytes = ok ? level_raw_bytes(d, w, h) : 0;
    std::vector<uint8_t> first((size_t)bytes);
    if (!ok || bytes > SIZE_MAX || pread(fd, first.data(), first.size(), 128) != (ssize_t)first.size()) ok = false;
    close(fd);
    if (ok) key = utx_key(&crc_tables, d.fourcc, w, h, first.data(), first.size());
    return ok;
}
template <typename Predicate> bool sample_pack(const std::string &path, const tvtx_header &h, const std::vector<FileInfo> &files,
                                                Predicate include, size_t limit = 64)
{
    std::vector<const FileInfo *> candidates;
    for (const auto &f : files) if (include(f)) candidates.push_back(&f);
    if (candidates.empty()) return true;
    size_t count = std::min(limit, candidates.size());
    for (size_t i = 0; i < count; ++i) {
        size_t index = count == 1 ? 0 : i * (candidates.size() - 1) / (count - 1);
        uint64_t key = 0; tvtx_dds d{};
        if (!texture_key(*candidates[index], key, d) || !pack_has_key(path, h, key, d)) return false;
    }
    return true;
}
uint64_t level_raw_bytes(const tvtx_dds &d, uint32_t w, uint32_t h)
{ return (uint64_t)((w + 3) / 4) * ((h + 3) / 4) * d.block; }
void dimensions(const tvtx_dds &d, uint32_t level, uint32_t &w, uint32_t &h)
{
    w = std::max(1u, d.width >> level); h = std::max(1u, d.height >> level);
}
uint64_t estimate(const tvtx_dds &d, int family)
{
    uint64_t total = 0;
    for (uint32_t face = 0; face < d.faces; ++face) for (uint32_t l = 0; l < d.mips; ++l) {
        uint32_t w, h; dimensions(d, l, w, h);
        total += level_raw_bytes(d, w, h) + tvtx_level_bytes(family == TVTX_ASTC ? TVTX_GL_ASTC_4x4 : TVTX_GL_ETC2_RGBA8, w, h) + sizeof(utx_entry);
    }
    return total;
}
void mkdirs(const std::string &path)
{
    struct stat st{};
    if (!stat(path.c_str(), &st)) { if (!S_ISDIR(st.st_mode)) throw std::runtime_error(path + " is not a directory"); return; }
    size_t slash = path.find_last_of('/');
    if (slash != std::string::npos && slash) mkdirs(path.substr(0, slash));
    if (mkdir(path.c_str(), 0755) && errno != EEXIST) throw std::runtime_error("Cannot create " + path + ": " + strerror(errno));
}
void write_all(int fd, const void *data, size_t size)
{
    const uint8_t *p = (const uint8_t *)data;
    while (size) {
        ssize_t n = write(fd, p, size);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) throw std::runtime_error(std::string("Cannot write texture pack: ") + strerror(errno));
        p += n; size -= (size_t)n;
    }
}
void check_cancel() { if (cancelled.load()) throw std::runtime_error("Cancelled"); }
void scan_log(int64_t total, const WalkStats &stats, const char *result)
{
#ifdef TEXCONV_CLI
    fprintf(stderr, "[texconv] scan %lld ms: %llu dirs, %llu textures, walk %lld ms, check of the pack %lld ms, result %s\n",
        (long long)total, (unsigned long long)stats.dirs, (unsigned long long)stats.textures,
        (long long)stats.walk_ms, (long long)stats.check_ms, result);
#else
    __android_log_print(ANDROID_LOG_INFO, "Cryostasis", "[texconv] scan %lld ms: %llu dirs, %llu textures, walk %lld ms, check of the pack %lld ms, result %s",
        (long long)total, (unsigned long long)stats.dirs, (unsigned long long)stats.textures,
        (long long)stats.walk_ms, (long long)stats.check_ms, result);
#endif
}
int scan_core(const char *game, const char *cache, int64_t out[6])
{
    auto started = std::chrono::steady_clock::now();
    WalkStats stats{};
    /* A conversion may run at the same time: its state, message and partial pack are not touched then. */
    std::unique_lock<std::mutex> operation(operation_lock, std::try_to_lock);
    try {
        if (operation.owns_lock()) {
            const std::string where = cache && *cache ? cache : (game ? game : "");
            if (!where.empty()) unlink((pack_path(where) + ".part").c_str());
        }
        uint64_t source_bytes = 0;
        std::vector<FileInfo> files = find_dds(game ? game : "", source_bytes, &stats);
        stats.textures = files.size();
        uint64_t hash = source_hash(files), newest = 0;
        for (const auto &f : files) newest = std::max<uint64_t>(newest, (uint64_t)std::max<int64_t>(0, f.mtime));
        std::string root = cache && *cache ? cache : (game ? game : "");
        std::string existing = pack_path(root);
        tvtx_header h{}; uint64_t pack_size = 0;
        struct stat pack_stat{};
        bool exists = !stat(existing.c_str(), &pack_stat);
        bool pack_ok = valid_pack(existing, h, pack_size);
        std::string result = "none";
        uint32_t covered = 0;
        int family = 0;
        auto check_started = std::chrono::steady_clock::now();
        if (exists) {
            if (!pack_ok) result = "incomplete";
            else {
                /* A record of another pack (killed between the two renames, pack copied in) counts as none. */
                SourceRecord record{};
                bool has_record = read_record(record_path(root), record) && record_fits(record, h, pack_size);
                if (has_record && record.hash != hash) result = "outdated";
                else if (has_record) {
                    covered = record.mask;
                    bool same = true;
                    if (record.mtime != (int64_t)newest) {
                        same = sample_pack(existing, h, files, [&](const FileInfo &f) {
                            return (covered & source_bit(f.fourcc)) && f.mtime > record.mtime; });
                        if (same) { record.mtime = (int64_t)newest; write_record(record_path(root), record); }
                    }
                    result = same ? "complete" : "outdated";
                } else {
                    for (uint32_t bit = 1; bit <= 4; bit <<= 1)
                        if ((source_mask(files) & bit) &&
                            sample_pack(existing, h, files, [&](const FileInfo &f) { return source_bit(f.fourcc) == bit; }, 32)) covered |= bit;
                    result = covered ? "complete" : "outdated";
                    if (covered) write_record(record_path(root), SourceRecord{pack_size, h.index_offset, h.count, source_bytes, hash,
                                                                             (int64_t)newest, covered, (uint32_t)files.size()});
                }
                if (result == "complete") family = (int)h.family;
            }
        }
        stats.check_ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - check_started).count();
        out[0] = (int64_t)files.size(); out[1] = (int64_t)source_bytes; out[2] = family;
        out[3] = family ? h.count : 0; out[4] = family ? (int64_t)pack_size : 0; out[5] = family ? covered : 0;
        if (operation.owns_lock()) { message(""); progress.state = TEXCONV_IDLE; }
        scan_log(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - started).count(), stats, result.c_str());
        return 0;
    } catch (const std::exception &e) {
        if (operation.owns_lock()) fail(e.what());
        scan_log(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - started).count(), stats, "incomplete");
        return -1;
    }
}
int convert_core(const char *game, const char *cache, int family, uint32_t requested_mask)
{
    std::lock_guard<std::mutex> lock(operation_lock);
    cancelled = false; message(""); progress.state = TEXCONV_SCANNING;
    try {
        if (family != TVTX_ETC2 && family != TVTX_ASTC) throw std::runtime_error("Unknown texture format");
        uint64_t source_bytes = 0;
        std::vector<FileInfo> files = find_dds(game ? game : "", source_bytes);
        std::string root = cache && *cache ? cache : game;
        std::string final_path = pack_path(root), part_path = final_path + ".part";
        tvtx_header old_header{}; uint64_t old_size = 0;
        bool old_pack = valid_pack(final_path, old_header, old_size) && old_header.family == (uint32_t)family;
        SourceRecord old_record{};
        uint32_t mask = requested_mask & 7u;
        if (!mask) throw std::runtime_error("No source texture formats selected");
        if (old_pack) {
            if (read_record(record_path(root), old_record) && record_fits(old_record, old_header, old_size)) mask |= old_record.mask;
            else { old_record = SourceRecord{}; mask = 7u; }
        }
        /* Unchanged textures of an old pack are only looked up again, they need no new space. */
        const bool same_sources = old_record.pack_size && old_record.hash == source_hash(files);
        std::vector<FileInfo> valid;
        uint64_t pack_estimate = old_pack ? old_header.index_offset + (uint64_t)old_header.count * sizeof(utx_entry) : sizeof(tvtx_header), dds_total = 0;
        for (const FileInfo &f : files) {
            check_cancel();
            uint32_t bit = source_bit(f.fourcc);
            if (!(mask & bit)) continue;
            bool known = same_sources && (old_record.mask & bit) && f.mtime <= old_record.mtime;
            uint8_t b[128]; tvtx_dds d{};
            if (read_header(f, b) && tvtx_dds_bytes(b, f.size, &d)) {
                valid.push_back(f); dds_total += f.size; if (!known) pack_estimate += estimate(d, family);
            }
        }
        if (valid.empty()) throw std::runtime_error("No supported DXT1/3/5 DDS files were found under Data");
        const std::string out_dir = root + "/Data";
        mkdirs(out_dir);
        if (unlink(part_path.c_str()) && errno != ENOENT)
            throw std::runtime_error(std::string("Cannot remove stale partial texture pack: ") + strerror(errno));
        struct statvfs space{};
        if (statvfs(out_dir.c_str(), &space)) throw std::runtime_error("Cannot check free space in " + out_dir);
        uint64_t free_bytes = (uint64_t)space.f_bavail * space.f_frsize;
        uint64_t margin = std::max<uint64_t>(128ull << 20, pack_estimate / 5);
        if (pack_estimate > UINT64_MAX - margin || free_bytes < pack_estimate + margin)
            throw std::runtime_error("Not enough free space for the texture pack and its safety margin");
        int fd = open(part_path.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
        if (fd < 0) throw std::runtime_error("Cannot create " + part_path + ": " + strerror(errno));
        int old_index_fd = -1;
        try {
            uint64_t cursor = sizeof(tvtx_header);
            std::map<uint64_t, utx_entry> entries;
            if (old_pack) {
                old_index_fd = open(final_path.c_str(), O_RDONLY | O_CLOEXEC);
                if (old_index_fd < 0) throw std::runtime_error("Cannot open existing texture pack for extension");
                std::vector<uint8_t> chunk(1u << 20);
                uint64_t copied = 0;
                while (copied < old_header.index_offset) {
                    size_t amount = (size_t)std::min<uint64_t>(chunk.size(), old_header.index_offset - copied);
                    ssize_t got = pread(old_index_fd, chunk.data(), amount, (off_t)copied);
                    if (got <= 0) throw std::runtime_error("Cannot read existing texture pack");
                    write_all(fd, chunk.data(), (size_t)got); copied += (size_t)got;
                }
                cursor = old_header.index_offset;
            } else {
                tvtx_header blank{}; write_all(fd, &blank, sizeof blank);
            }
            progress.total = (int64_t)valid.size(); progress.done = 0;
            progress.bytes_total = (int64_t)dds_total; progress.bytes_done = 0; progress.state = TEXCONV_CONVERTING;
            for (const FileInfo &f : valid) {
                check_cancel();
                std::vector<uint8_t> dds = read_file(f); tvtx_dds d{};
                uint64_t dds_bytes = tvtx_dds_bytes(dds.data(), dds.size(), &d);
                uint8_t *encoded = nullptr; uint64_t encoded_size = 0; uint32_t gl_format = 0, flags = 0;
                if (!dds_bytes || texconv_convert_dds(dds.data(), dds_bytes, family, &encoded, &encoded_size, &gl_format, &flags))
                    throw std::runtime_error("Cannot encode " + f.path);
                std::unique_ptr<uint8_t, decltype(&texconv_free)> encoded_owner(encoded, texconv_free);
                uint64_t expected_encoded = 0;
                for (uint32_t face = 0; face < d.faces; ++face) for (uint32_t mip = 0; mip < d.mips; ++mip) {
                    uint32_t w, h; dimensions(d, mip, w, h); expected_encoded += tvtx_level_bytes(gl_format, w, h);
                }
                if (encoded_size != expected_encoded) throw std::runtime_error("Texture encoder returned an invalid mip chain: " + f.path);
                const uint8_t *raw = dds.data() + 128, *converted = encoded_owner.get();
                for (uint32_t face = 0; face < d.faces; ++face) for (uint32_t mip = 0; mip < d.mips; ++mip) {
                    check_cancel(); uint32_t w, h; dimensions(d, mip, w, h);
                    uint64_t raw_size = level_raw_bytes(d, w, h), data_size = tvtx_level_bytes(gl_format, w, h);
                    if (raw_size > UINT32_MAX || data_size > UINT32_MAX) throw std::runtime_error("DDS level is too large");
                    uint64_t key = utx_key(&crc_tables, d.fourcc, w, h, raw, (size_t)raw_size);
                    if (entries.find(key) == entries.end() &&
                        (!old_pack || !pack_has_key_fd(old_index_fd, old_header, key, d))) {
                        utx_entry e{}; e.key = key; e.raw_offset = cursor; e.raw_bytes = (uint32_t)raw_size;
                        write_all(fd, raw, (size_t)raw_size); cursor += raw_size;
                        e.data_offset = cursor; e.data_bytes = (uint32_t)data_size; e.gl_format = gl_format;
                        write_all(fd, converted, (size_t)data_size); cursor += data_size;
                        e.width = (uint16_t)w; e.height = (uint16_t)h; e.levels = 1; e.dxt = (uint16_t)(d.fourcc >> 24);
                        entries.emplace(key, e);
                    }
                    raw += raw_size; converted += data_size;
                }
                progress.done.fetch_add(1); progress.bytes_done.fetch_add((int64_t)f.size);
#ifdef TEXCONV_CLI
                const char *delay = getenv("CRYO_TEXCONV_TEST_DELAY_MS");
                if (delay && atoi(delay) > 0) usleep((useconds_t)atoi(delay) * 1000);
#endif
            }
            check_cancel(); progress.state = TEXCONV_FINISHING;
            uint64_t index_offset = cursor;
            uint64_t output_count64 = entries.size() + (old_pack ? old_header.count : 0u);
            if (output_count64 > UINT32_MAX) throw std::runtime_error("Texture index has too many entries");
            std::vector<utx_entry> merged; merged.reserve(4096);
            uint32_t output_count = 0;
            auto emit_entry = [&](const utx_entry &entry) {
                merged.push_back(entry); ++output_count;
                if (merged.size() == merged.capacity()) { write_all(fd, merged.data(), merged.size() * sizeof(utx_entry)); merged.clear(); }
            };
            auto added = entries.begin();
            if (old_pack) {
                const uint32_t batch_size = 4096;
                std::vector<utx_entry> previous(batch_size);
                for (uint32_t offset = 0; offset < old_header.count;) {
                    uint32_t amount = std::min(batch_size, old_header.count - offset);
                    size_t bytes = (size_t)amount * sizeof(utx_entry);
                    ssize_t got = pread(old_index_fd, previous.data(), bytes,
                                        (off_t)(old_header.index_offset + (uint64_t)offset * sizeof(utx_entry)));
                    if (got != (ssize_t)bytes) throw std::runtime_error("Cannot read existing texture index");
                    for (uint32_t i = 0; i < amount; ++i) {
                        const utx_entry &old = previous[i];
                        while (added != entries.end() && added->first < old.key) { emit_entry(added->second); ++added; }
                        if (added != entries.end() && added->first == old.key) ++added;
                        emit_entry(old);
                    }
                    offset += amount;
                }
            }
            while (added != entries.end()) { emit_entry(added->second); ++added; }
            if (!merged.empty()) write_all(fd, merged.data(), merged.size() * sizeof(utx_entry));
            if (old_index_fd >= 0) { close(old_index_fd); old_index_fd = -1; }
            tvtx_header header{}; header.magic = TVTX_MAGIC; header.version = TVTX_VERSION; header.family = (uint32_t)family;
            header.count = output_count; header.index_offset = index_offset;
            header.payload_bytes = index_offset - sizeof(header); header.source_bytes = dds_total; header.sources = (uint32_t)valid.size();
            header.skipped = (uint32_t)(files.size() - valid.size());
            if (pwrite(fd, &header, sizeof header, 0) != (ssize_t)sizeof header) throw std::runtime_error("Cannot finish UTX3 header");
            if (fsync(fd)) throw std::runtime_error(std::string("Cannot sync texture pack: ") + strerror(errno));
            if (close(fd)) { fd = -1; throw std::runtime_error("Cannot close texture pack"); }
            fd = -1;
            if (rename(part_path.c_str(), final_path.c_str())) throw std::runtime_error(std::string("Cannot install texture pack: ") + strerror(errno));
            int dirfd = open(out_dir.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
            if (dirfd >= 0) { fsync(dirfd); close(dirfd); }
            struct stat installed{};
            if (!stat(final_path.c_str(), &installed)) {
                uint64_t newest = 0; for (const auto &f : files) newest = std::max<uint64_t>(newest, (uint64_t)std::max<int64_t>(0, f.mtime));
                uint32_t record_mask = old_record.mask | source_mask(valid);
                SourceRecord record{(uint64_t)installed.st_size, header.index_offset, header.count, source_bytes, source_hash(files),
                                    (int64_t)newest, record_mask, (uint32_t)files.size()};
                write_record(record_path(root), record);
            }
            progress.done = (int64_t)valid.size(); progress.bytes_done = (int64_t)dds_total;
            progress.state = TEXCONV_DONE; message("Texture pack ready");
            return 0;
        } catch (...) { if (fd >= 0) close(fd); if (old_index_fd >= 0) close(old_index_fd); unlink(part_path.c_str()); throw; }
    } catch (const std::exception &e) {
        bool was_cancelled = cancelled.load() || !strcmp(e.what(), "Cancelled");
        fail(e.what()); if (was_cancelled) progress.state = TEXCONV_CANCELLED;
        return -1;
    }
}
int undo_core(const char *game, const char *cache)
{
    std::lock_guard<std::mutex> lock(operation_lock);
    const std::string root = cache && *cache ? cache : game;
    const std::string file = pack_path(root);
    if (unlink((file + ".part").c_str()) && errno != ENOENT) { fail(std::string("Cannot remove partial texture pack: ") + strerror(errno)); return -1; }
    if (unlink((record_path(root) + ".part").c_str()) && errno != ENOENT) { fail(std::string("Cannot remove partial texture record: ") + strerror(errno)); return -1; }
    if (unlink(file.c_str()) && errno != ENOENT) { fail(std::string("Cannot remove texture pack: ") + strerror(errno)); return -1; }
    if (unlink(record_path(root).c_str()) && errno != ENOENT) { fail(std::string("Cannot remove texture record: ") + strerror(errno)); return -1; }
    message("Texture pack removed"); progress.state = TEXCONV_IDLE; return 0;
}
}

extern "C" int cryo_tex_scan(const char *game, const char *cache, int64_t out[6]) { return scan_core(game, cache, out); }
extern "C" int cryo_tex_convert(const char *game, const char *cache, int family) { return convert_core(game, cache, family, 7); }
extern "C" int cryo_tex_convert_sources(const char *game, const char *cache, int family, uint32_t mask) { return convert_core(game, cache, family, mask); }
extern "C" int cryo_tex_undo(const char *game, const char *cache) { return undo_core(game, cache); }
extern "C" void cryo_tex_cancel(void) { cancelled = true; }
extern "C" void cryo_tex_progress(int64_t out[4])
{
    out[0] = progress.done.load(); out[1] = progress.total.load();
    out[2] = progress.bytes_done.load(); out[3] = progress.bytes_total.load();
}
extern "C" int cryo_tex_state(void) { return progress.state.load(); }
extern "C" const char *cryo_tex_message(void)
{
    static thread_local std::string copy;
    std::lock_guard<std::mutex> g(message_lock); copy = last_message; return copy.c_str();
}

#ifndef TEXCONV_CLI
static std::string from_java(JNIEnv *env, jstring s)
{
    if (!s) return std::string(); const char *p = env->GetStringUTFChars(s, nullptr);
    if (!p) return std::string(); std::string out(p); env->ReleaseStringUTFChars(s, p); return out;
}
extern "C" JNIEXPORT jlongArray JNICALL Java_org_cryostasis_port_TextureConverter_nativeScan(JNIEnv *env, jclass, jstring game,
    jstring cache, jstring, jint)
{
    int64_t v[6]{}; std::string g = from_java(env, game), c = from_java(env, cache);
    if (cryo_tex_scan(g.c_str(), c.c_str(), v)) return nullptr;
    jlong values[6]; for (int i = 0; i < 6; ++i) values[i] = (jlong)v[i];
    jlongArray out = env->NewLongArray(6); if (out) env->SetLongArrayRegion(out, 0, 6, values); return out;
}
extern "C" JNIEXPORT jint JNICALL Java_org_cryostasis_port_TextureConverter_nativeConvert(JNIEnv *env, jclass, jstring game,
    jstring cache, jint family, jint, jstring, jint, jint sources)
{
    std::string g = from_java(env, game), c = from_java(env, cache); return cryo_tex_convert_sources(g.c_str(), c.c_str(), family, (uint32_t)sources);
}
extern "C" JNIEXPORT jint JNICALL Java_org_cryostasis_port_TextureConverter_nativeUndo(JNIEnv *env, jclass, jstring game, jstring cache)
{
    std::string g = from_java(env, game), c = from_java(env, cache); return cryo_tex_undo(g.c_str(), c.c_str());
}
extern "C" JNIEXPORT void JNICALL Java_org_cryostasis_port_TextureConverter_nativeCancel(JNIEnv *, jclass) { cryo_tex_cancel(); }
extern "C" JNIEXPORT jlongArray JNICALL Java_org_cryostasis_port_TextureConverter_nativeProgress(JNIEnv *env, jclass)
{
    int64_t v[4]; cryo_tex_progress(v); jlong values[4]; for (int i = 0; i < 4; ++i) values[i] = (jlong)v[i];
    jlongArray out = env->NewLongArray(4); if (out) env->SetLongArrayRegion(out, 0, 4, values); return out;
}
extern "C" JNIEXPORT jstring JNICALL Java_org_cryostasis_port_TextureConverter_nativeMessage(JNIEnv *env, jclass)
{ return env->NewStringUTF(cryo_tex_message()); }
#endif

#ifdef TEXCONV_CLI
int main(int argc, char **argv)
{
    if (argc == 4 && !strcmp(argv[1], "scan")) {
        int64_t values[6]{};
        if (cryo_tex_scan(argv[2], argv[3], values)) { fprintf(stderr, "%s\n", cryo_tex_message()); return 1; }
        printf("textures=%lld bytes=%lld family=%lld entries=%lld pack_bytes=%lld mask=%lld\n",
               (long long)values[0], (long long)values[1], (long long)values[2], (long long)values[3], (long long)values[4], (long long)values[5]);
        return 0;
    }
    if ((argc == 5 || argc == 6) && !strcmp(argv[1], "convert")) {
        int family = atoi(argv[4]); uint32_t mask = argc == 6 ? (uint32_t)strtoul(argv[5], nullptr, 0) : 7u;
        if (cryo_tex_convert_sources(argv[2], argv[3], family, mask)) { fprintf(stderr, "%s\n", cryo_tex_message()); return 1; }
        return 0;
    }
    if (argc == 4 && !strcmp(argv[1], "undo")) return cryo_tex_undo(argv[2], argv[3]) ? 1 : 0;
    if (argc == 4 && !strcmp(argv[1], "quality")) {
        std::ifstream in(argv[2], std::ios::binary);
        std::vector<uint8_t> dds((std::istreambuf_iterator<char>(in)), {});
        tvtx_dds d{}; int family = atoi(argv[3]);
        if (dds.empty() || !tvtx_dds_bytes(dds.data(), dds.size(), &d)) return 2;
        uint8_t *encoded = nullptr; uint64_t encoded_size = 0; uint32_t gl = 0, flags = 0;
        if (texconv_convert_dds(dds.data(), dds.size(), family, &encoded, &encoded_size, &gl, &flags)) return 3;
        uint64_t offset = 0, pixels = 0; long double error = 0;
        for (uint32_t face = 0; face < d.faces; ++face) for (uint32_t level = 0; level < d.mips; ++level) {
            uint32_t w, h; dimensions(d, level, w, h);
            std::vector<uint8_t> original((size_t)w * h * 4), decoded((size_t)w * h * 4);
            if (texconv_decode_dxt(dds.data(), dds.size(), face, level, original.data()) ||
                texconv_decode_converted(gl, encoded + offset, w, h, decoded.data())) { texconv_free(encoded); return 4; }
            for (size_t i = 0; i < original.size(); ++i) { int delta = (int)original[i] - decoded[i]; error += delta * delta; }
            pixels += original.size(); offset += tvtx_level_bytes(gl, w, h);
        }
        long double mse = error / pixels;
        double psnr = mse == 0 ? 99.0 : (double)(10.0L * log10l(65025.0L / mse));
        const char *fmt = d.fourcc == 0x31545844u ? "DXT1" : d.fourcc == 0x33545844u ? "DXT3" : "DXT5";
        printf("format=%s family=%s mips=%u faces=%u bytes=%llu psnr=%.4f\n", fmt,
               family == TVTX_ASTC ? "ASTC" : "ETC2", d.mips, d.faces, (unsigned long long)encoded_size, psnr);
        texconv_free(encoded); return 0;
    }
    fprintf(stderr, "usage: texconv-cli scan <game> <cache> | convert <game> <cache> <family> | quality <dds> <family> | undo <game> <cache>\n");
    return 64;
}
#endif
