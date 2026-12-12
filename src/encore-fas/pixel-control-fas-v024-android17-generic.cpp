// Copyright 2026 Pixel CP41 adaptation contributors. Apache-2.0.
// Owns only seven minimum-frequency requests. Journal precedes every write.
#include <algorithm>
#include <array>
#include <cerrno>
#include <cmath>
#include <csignal>
#include <deque>
#include <elf.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dirent.h>
#include <fstream>
#include <sstream>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#include <fcntl.h>
#include <poll.h>
#include <regex>
#include <map>
#include "fas-rs-frequency.h"
#include <sys/file.h>
#include <sys/mman.h>
#include <sys/prctl.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/system_properties.h>
#include <sys/wait.h>
#include <unistd.h>

static const std::string cfg = "/data/adb/.config/encore_pixel_cp41";
static const std::string mod = "/data/adb/modules/encore_pixel_cp41";
static volatile sig_atomic_t stopping = 0;
static void stop(int) { stopping = 1; }
static long monotime() { timespec t{}; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec; }
static std::string readstr(const std::string& p) {
    std::ifstream f(p); std::ostringstream s; s << f.rdbuf(); return s.str();
}

static bool elf_range(size_t file_size, uint64_t offset, uint64_t length) {
    return offset <= file_size && length <= static_cast<uint64_t>(file_size) - offset;
}

// Resolve the uprobe target from libgui's exported dynamic symbol table.  The
// system library is stripped of its full .symtab on some builds, so .dynsym
// is preferred and .symtab is accepted as a harmless fallback.  No fixed
// build hash or function offset is trusted here: each QPR can move the entry.
static bool elf_queuebuffer_offset(const char* filename, std::string& offset_text) {
    offset_text.clear();
    int fd = open(filename, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return false;
    struct stat file_stat{};
    if (fstat(fd, &file_stat) != 0 || file_stat.st_size < static_cast<off_t>(sizeof(Elf64_Ehdr))) {
        close(fd); return false;
    }
    const size_t file_size = static_cast<size_t>(file_stat.st_size);
    void* mapping = mmap(nullptr, file_size, PROT_READ, MAP_PRIVATE, fd, 0);
    close(fd);
    if (mapping == MAP_FAILED) return false;
    const auto* bytes = static_cast<const unsigned char*>(mapping);
    const auto* header = reinterpret_cast<const Elf64_Ehdr*>(bytes);
    bool found = false;
    bool bad = false;
    uint64_t found_value = 0;
    do {
        if (memcmp(header->e_ident, ELFMAG, SELFMAG) != 0
            || header->e_ident[EI_CLASS] != ELFCLASS64
            || header->e_ident[EI_DATA] != ELFDATA2LSB
            || header->e_machine != EM_AARCH64
            || header->e_type != ET_DYN
            || header->e_shentsize != sizeof(Elf64_Shdr)
            || header->e_shoff == 0 || header->e_shnum == 0
            || !elf_range(file_size, header->e_shoff,
                          static_cast<uint64_t>(header->e_shentsize) * header->e_shnum)) {
            break;
        }
        if (header->e_phentsize != sizeof(Elf64_Phdr) || header->e_phnum == 0
            || header->e_phoff == 0
            || !elf_range(file_size, header->e_phoff,
                          static_cast<uint64_t>(header->e_phentsize) * header->e_phnum)) {
            break;
        }
        const auto* programs = reinterpret_cast<const Elf64_Phdr*>(bytes + header->e_phoff);
        const auto* sections = reinterpret_cast<const Elf64_Shdr*>(bytes + header->e_shoff);
        const uint64_t section_count = header->e_shnum;
        for (uint64_t section_index = 0; section_index < section_count && !bad; ++section_index) {
            const auto& symbols_section = sections[section_index];
            if (symbols_section.sh_type != SHT_DYNSYM && symbols_section.sh_type != SHT_SYMTAB)
                continue;
            if (symbols_section.sh_link >= section_count
                || symbols_section.sh_entsize != sizeof(Elf64_Sym)
                || symbols_section.sh_size < sizeof(Elf64_Sym)
                || !elf_range(file_size, symbols_section.sh_offset, symbols_section.sh_size))
                continue;
            const auto& strings_section = sections[symbols_section.sh_link];
            if (strings_section.sh_type != SHT_STRTAB
                || !elf_range(file_size, strings_section.sh_offset, strings_section.sh_size))
                continue;
            const auto* symbols = bytes + symbols_section.sh_offset;
            const auto* strings = reinterpret_cast<const char*>(bytes + strings_section.sh_offset);
            const uint64_t symbol_count = symbols_section.sh_size / symbols_section.sh_entsize;
            for (uint64_t symbol_index = 0; symbol_index < symbol_count; ++symbol_index) {
                const uint64_t symbol_offset = symbol_index * symbols_section.sh_entsize;
                if (!elf_range(file_size, symbols_section.sh_offset + symbol_offset, sizeof(Elf64_Sym)))
                    break;
                const auto* symbol = reinterpret_cast<const Elf64_Sym*>(symbols + symbol_offset);
                if (symbol->st_name >= strings_section.sh_size || symbol->st_shndx == SHN_UNDEF
                    || symbol->st_value == 0 || symbol->st_size < 4
                    || (symbol->st_value & 3) != 0 || ELF64_ST_TYPE(symbol->st_info) != STT_FUNC)
                    continue;
                const char* name = strings + symbol->st_name;
                const size_t remaining = strings_section.sh_size - symbol->st_name;
                const void* terminator = memchr(name, '\0', remaining);
                if (!terminator) continue;
                const std::string_view symbol_name(name,
                    static_cast<const char*>(terminator) - name);
                // Android's current name includes the ANativeWindow parameter;
                // matching the stable Surface method prefix also handles ABI
                // spelling changes while excluding hook_queueBuffer_DEPRECATE.
                if (symbol_name.find("_ZN7android7Surface16hook_queueBuffer") == 0
                    && symbol_name.find("_DEPRECATE") == std::string_view::npos) {
                    bool mapped = false;
                    for (uint16_t program_index = 0; program_index < header->e_phnum; ++program_index) {
                        const auto& program = programs[program_index];
                        if (program.p_type != PT_LOAD || !(program.p_flags & PF_X)
                            || symbol->st_value < program.p_vaddr)
                            continue;
                        const uint64_t delta = symbol->st_value - program.p_vaddr;
                        if (delta > program.p_filesz || 4 > program.p_filesz - delta
                            || !elf_range(file_size, program.p_offset, program.p_filesz))
                            continue;
                        const uint64_t offset = program.p_offset + delta;
                        if (offset & 3) continue;
                        if (found && found_value != offset) bad = true;
                        found_value = offset;
                        found = mapped = true;
                    }
                    if (!mapped) bad = true;
                }
            }
        }
    } while (false);
    munmap(mapping, file_size);
    if (!found || bad) return false;
    std::ostringstream value;
    value << "0x" << std::hex << found_value;
    offset_text = value.str();
    return true;
}
static int configured_target(const std::string& package) {
    static std::string cached_path;
    static long long cached_sec = -1, cached_nsec = -1, cached_size = -1;
    static ino_t cached_ino = 0;
    static std::unordered_map<std::string, int> cached_targets;

    const std::string path = cfg + "/gamelist.json";
    struct stat st{};
    if (stat(path.c_str(), &st) != 0) {
        cached_targets.clear();
        cached_sec = cached_nsec = cached_size = -1;
        cached_ino = 0;
        return 0;
    }
    if (path != cached_path || st.st_mtim.tv_sec != cached_sec
        || st.st_mtim.tv_nsec != cached_nsec || st.st_size != cached_size
        || st.st_ino != cached_ino) {
        cached_targets.clear();
        const std::string games = readstr(path);
        const std::regex entry("\\\"([^\\\"]+)\\\"\\s*:\\s*\\{[^}]*\\\"target_fps\\\"\\s*:\\s*(\\d+)\\s*[,}]");
        for (std::sregex_iterator it(games.begin(), games.end(), entry), end; it != end; ++it) {
            if (it->size() < 3) continue;
            const std::string rate = (*it)[2].str();
            int parsed = 0;
            if (rate == "30" || rate == "60" || rate == "90" || rate == "120") parsed = std::atoi(rate.c_str());
            cached_targets[(*it)[1].str()] = parsed;
        }
        cached_path = path;
        cached_sec = st.st_mtim.tv_sec;
        cached_nsec = st.st_mtim.tv_nsec;
        cached_size = st.st_size;
        cached_ino = st.st_ino;
    }
    auto it = cached_targets.find(package);
    return it == cached_targets.end() ? 0 : it->second;
}
static long number(const std::string& p) {
    std::istringstream s(readstr(p)); long n = -1; s >> n; return n;
}
static bool writeval(const std::string& p, long n) {
    int fd = open(p.c_str(), O_WRONLY | O_CLOEXEC);
    if (fd < 0) return false;
    std::string v = std::to_string(n) + "\n";
    bool ok = write(fd, v.data(), v.size()) == static_cast<ssize_t>(v.size());
    int saved_errno = errno;
    close(fd);
    long after = number(p);
    if (!ok || after != n) fprintf(stderr, "writeval %s requested=%ld readback=%ld write_ok=%d errno=%d\n", p.c_str(), n, after, ok, saved_errno);
    return ok && after == n;
}
static bool atomicfile(const std::string& p, const std::string& s, bool sync = true) {
    std::string tmp = p + ".tmp";
    int fd = open(tmp.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
    if (fd < 0) return false;
    bool ok = write(fd, s.data(), s.size()) == static_cast<ssize_t>(s.size()) && (!sync || fsync(fd) == 0);
    close(fd);
    if (!ok || rename(tmp.c_str(), p.c_str()) != 0) return false;
    if (!sync) return true;
    int dir = open(p.substr(0, p.rfind('/')).c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (dir < 0) return false;
    ok = fsync(dir) == 0; close(dir); return ok;
}
static void log(const std::string& s) {
    const std::string log_path = cfg + "/controller.log";
    struct stat st{};
    if (stat(log_path.c_str(), &st) == 0 && st.st_size > 512 * 1024) {
        rename(log_path.c_str(), (log_path + ".old").c_str());
    }
    std::string msg = s;
    while (!msg.empty() && (msg.back() == '\n' || msg.back() == '\r')) msg.pop_back();
    FILE* f = fopen(log_path.c_str(), "a");
    if (f) { fprintf(f, "%ld %s\n", monotime(), msg.c_str()); fclose(f); }
}
static int smooth_thermal_cap(int current, long temp) {
    if (current < 0 || current > 3) current = 3;
    if (temp < 0 || temp > 600) return current;
    // Temperature is reported in deci-degrees Celsius. Escalation is
    // aggressive; recovery requires a 1 C margin to prevent oscillation.
    if (current == 0 && temp <= 410) return 1;
    if (current <= 1 && temp <= 400) return 2;
    if (current <= 2 && temp <= 390) return 3;
    if (temp >= 420) return std::min(current, 0);
    if (temp >= 410) return std::min(current, 1);
    if (temp >= 400) return std::min(current, 2);
    return current;
}
struct Node {
    std::string path, table, maximum;
    long full, lite, boost = 0, original = -1, last = -1, prior = -1;
    bool active = false, blocked = false;
    std::vector<long> freqs{};
};
static std::vector<long> frequencies(const std::string& path) {
    std::vector<long> out; std::istringstream s(readstr(path)); long v;
    while (s >> v) if (v > 0) out.push_back(v);
    std::sort(out.begin(), out.end());
    out.erase(std::unique(out.begin(), out.end()), out.end());
    return out;
}
static long table_fraction(const std::vector<long>& values, double fraction, long fallback) {
    if (values.empty()) return fallback;
    fraction = std::max(0.0, std::min(1.0, fraction));
    size_t index = static_cast<size_t>(std::llround(fraction * (values.size() - 1)));
    return values[index];
}
static std::vector<Node> make_nodes() {
    std::vector<Node> n;
    int ids[] = {0, 2, 5, 7};
    long full[] = {729000, 1401000, 1401000, 1305000};
    long lite[] = {533000, 1075000, 1075000, 1036000};
    long boost[] = {1036000, 1785000, 1785000, 1766000};
    for (int i = 0; i < 4; ++i) {
        std::string p = "/sys/devices/system/cpu/cpufreq/policy" + std::to_string(ids[i]) + "/";
        auto freqs = frequencies(p + "scaling_available_frequencies");
        // Select from the live table. The fallback preserves the known-good
        // CP41 values when the node is temporarily unavailable during boot.
        n.push_back({p + "vote_manager/debug_min_freq", p + "scaling_available_frequencies", p + "scaling_max_freq",
            // Start games from a moderate floor; FAS raises this in stages.
            table_fraction(freqs, .34, full[i]),
            table_fraction(freqs, .32, lite[i]),
            // Prime core gets a higher envelope; thermal caps still apply.
            table_fraction(freqs, ids[i] == 7 ? .82 : (ids[i] == 0 ? .70 : .76), boost[i]),
            -1, -1, -1, false, false, std::move(freqs)});
    }
    const char* dev[] = {"34f00000.gpu0", "200c0780.dsufreq", "irm_gmc_freq"};
    // Raise only the userspace floor request. Thermal HAL remains authoritative
    // for the actual ceiling; this cannot bypass hardware thermal protection.
    long df[] = {512000000, 960000000, 998000000};
    long dl[] = {448000000, 844000000, 998000000};
    long db[] = {921000000, 1843000000, 2227000000};
    for (int i = 0; i < 3; ++i) {
        std::string p = "/sys/class/devfreq/" + std::string(dev[i]) + "/";
        auto freqs = frequencies(p + "available_frequencies");
        // GPU starts near the 512 MHz OPP instead of jumping to 633 MHz.
        // Sustained frame deficit scales GPU up to 921 MHz and DSU to 1.84 GHz.
        double game_fraction = i == 0 ? .36 : .34;
        double boost_fraction = i == 0 ? .85 : (i == 1 ? .82 : .70);
        n.push_back({p + "vote_manager/debug_min_freq", p + "available_frequencies", p + "max_freq",
            table_fraction(freqs, game_fraction, df[i]),
            table_fraction(freqs, .32, dl[i]),
            table_fraction(freqs, boost_fraction, db[i]),
            -1, -1, -1, false, false, std::move(freqs)});
    }
    return n;
}
class Requests {
public:
    std::vector<Node> nodes;
    std::string journal, boot;
    Requests(std::vector<Node> n, std::string j, std::string b) : nodes(std::move(n)), journal(std::move(j)), boot(std::move(b)) {}
    long cpu_boost_span_khz() const {
        long span = 0;
        for (const auto& n : nodes) {
            if (n.path.find("/cpu/cpufreq/") != std::string::npos)
                span = std::max(span, n.boost - n.full);
        }
        return span;
    }
    bool save() {
        std::ostringstream s; s << boot << '\n';
        for (const auto& n : nodes) s << n.original << ' ' << n.last << ' ' << n.active << ' ' << n.blocked << ' ' << n.prior << '\n';
        // Journal is only consumed within the same boot (sysfs resets on reboot),
        // so atomic rename without fsync protects against process crashes without stalling gameplay IO.
        return atomicfile(journal, s.str(), false);
    }
    bool recover() {
        if (access(journal.c_str(), F_OK) != 0) return true;
        std::istringstream s(readstr(journal)); std::string id; s >> id;
        if (id != boot) return true; // sysfs requests reset on a different boot.
        auto backup = nodes;
        for (auto& n : nodes) {
            if (!(s >> n.original >> n.last >> n.active >> n.blocked >> n.prior) || (n.active && (n.original < 0 || n.last < 0 || n.prior < 0))) {
                nodes = backup; log("INVALID journal; refuse frequency control"); return false;
            }
        }
        bool ok = restore();
        if (ok) for (auto& n : nodes) n.blocked = false;
        return ok;
    }
    bool restore() {
        bool ok = true, changed = false;
        for (auto& n : nodes) {
            if (n.active) {
                changed = true;
                long cur = number(n.path);
                if (cur == n.last || cur == n.prior) {
                    if (!writeval(n.path, n.original)) { log("RESTORE FAILED " + n.path); ok = false; continue; }
                    log("RESTORE " + n.path + "=" + std::to_string(n.original));
                } else {
                    log("YIELD changed request " + n.path + "=" + std::to_string(cur));
                    n.blocked = true;
                }
                n.active = false;
            } else if (n.blocked) {
                long cur = number(n.path);
                if (cur == n.original || cur == 0) {
                    n.blocked = false;
                    changed = true;
                    log("UNBLOCK " + n.path + " restored by external writer");
                }
            }
        }
        return (changed ? save() : true) && ok;
    }
    static long staged_floor(const Node& n, int level) {
        if (level <= 0 || n.boost <= n.full) return n.full;
        if (level >= 3) return n.boost;
        const std::vector<long>& source = n.freqs.empty() ? frequencies(n.table) : n.freqs;
        std::vector<long> choices;
        choices.reserve(source.size());
        for (long value : source) if (value >= n.full && value <= n.boost) choices.push_back(value);
        if (choices.empty()) return n.full;
        size_t index = ((choices.size() - 1) * static_cast<size_t>(level) + 2) / 3;
        return choices[std::min(index, choices.size() - 1)];
    }
    static long clamp_floor(const Node& n, long requested, long ceiling) {
        if (ceiling <= 0) return 0;
        const std::vector<long>& choices = n.freqs.empty() ? frequencies(n.table) : n.freqs;
        return pixel_quantize_floor(choices, requested, ceiling);
    }
    int derived_boost(const std::map<int, long>* upstream) const {
        if (!upstream || upstream->empty()) return 0;
        int max_level = 0;
        for (const auto& n : nodes) {
            if (n.path.find("/cpu/cpufreq/policy") == std::string::npos) continue;
            auto at = n.path.find("/policy") + 7;
            int policy = std::atoi(n.path.c_str() + at);
            auto request = upstream->find(policy);
            if (request == upstream->end()) continue;
            long req = request->second;
            if (req > n.full && n.boost > n.full) {
                int node_level = pixel_frequency_boost_level(req, n.full, n.boost);
                max_level = std::max(max_level, node_level);
            }
        }
        return max_level;
    }
    bool apply(bool lite, int boost_level = 0, const std::map<int, long>* upstream = nullptr, int thermal_cap = 3, int milli_fps = 0, int target_fps = 0, bool allow_gpu_lift = true) {
        int computed_boost = !lite ? derived_boost(upstream) : 0;
        int effective_boost = std::min(std::max(boost_level, computed_boost), thermal_cap);
        size_t readable = 0;
        for (auto& n : nodes) {
            if (n.blocked) {
                long cur = number(n.path);
                if (cur == n.original || cur == 0) {
                    n.blocked = false;
                    save();
                    log("RE-ENGAGE unblocked node " + n.path);
                } else {
                    if (cur >= 0) ++readable;
                    continue;
                }
            }
            long cur = number(n.path), ceiling = number(n.maximum);
            if (cur < 0 || ceiling < 0) {
                log("TRANSIENT READ SKIP " + n.path);
                continue;
            }
            ++readable;
            if (n.active && cur != n.last) { n.active = false; n.blocked = true; save(); log("YIELD external writer " + n.path); continue; }
            if (!n.active) n.original = cur;
            int node_boost = effective_boost;
            if (!lite && n.path.find("34f00000.gpu0") != std::string::npos) {
                long gpu_cur = number("/sys/class/devfreq/34f00000.gpu0/cur_freq");
                if (gpu_cur > 0 && gpu_cur <= n.full && node_boost >= 2) {
                    // GPU is sitting at baseline floor; avoid jumping GPU on CPU-only pressure.
                    node_boost = 1;
                } else if (allow_gpu_lift && gpu_cur >= staged_floor(n, 2) && target_fps > 0 && milli_fps > 0
                           && milli_fps < (target_fps - 2) * 1000) {
                    // GPU is running near high OPP while missing target FPS; lift GPU independently.
                    node_boost = std::min(thermal_cap, std::max(node_boost, 2) + 1);
                }
            }
            long floor = lite ? n.lite : staged_floor(n, node_boost);
            if (!lite && upstream && n.path.find("/cpu/cpufreq/policy") != std::string::npos) {
                auto at = n.path.find("/policy") + 7;
                int policy = std::atoi(n.path.c_str() + at);
                auto request = upstream->find(policy);
                if (request != upstream->end()) {
                    // Upstream computes kHz; Pixel enforces the existing bounded
                    // boost envelope, thermal cap, journal, and current HAL ceiling.
                    long top = staged_floor(n, thermal_cap);
                    floor = std::clamp(request->second, n.lite, std::max(n.lite, top));
                }
            }
            long requested = std::max(n.original, floor);
            long want = clamp_floor(n, requested, ceiling);
            // Dynamic clamping: keep a valid floor at the thermal ceiling
            // instead of releasing to zero when Thermal HAL derates.
            if (cur == want) continue;
            if (want != requested) log("CLAMP " + n.path + " requested=" + std::to_string(requested) + " ceiling=" + std::to_string(ceiling) + " target=" + std::to_string(want));
            n.prior = cur;
            n.last = want; n.active = true;
            if (!save()) { restore(); return false; }
            if (!writeval(n.path, want)) {
                long after = number(n.path);
                if (after >= 0 && after != n.original) { n.last = after; n.prior = after; }
                log("WRITE FAILED " + n.path + " readback=" + std::to_string(after));
                restore();
                return false;
            }
            n.prior = want;
            if (!save()) { restore(); return false; }
            log("APPLY " + n.path + "=" + std::to_string(want));
        }
        if (readable == 0 && !nodes.empty()) { restore(); return false; }
        return true;
    }
    static bool can_write(const std::string& path) {
        int fd = open(path.c_str(), O_WRONLY | O_CLOEXEC);
        if (fd >= 0) { close(fd); return true; }
        return faccessat(AT_FDCWD, path.c_str(), W_OK, AT_EACCESS) == 0;
    }
    bool preflight(bool same_value_write) {
        for (const auto& n : nodes) {
            std::istringstream s(readstr(n.table)); long v;
            bool full = false, lite = false, boost = n.boost == 0;
            while (s >> v) { full |= v == n.full; lite |= v == n.lite; boost |= v == n.boost; }
            long min = number(n.path), max = number(n.maximum);
            bool writable = can_write(n.path);
            if (!full || !lite || !boost || min < 0 || max < min || !writable) {
                log("PREFLIGHT FAILED " + n.path + " full=" + std::to_string(full) + " lite=" + std::to_string(lite)
                    + " boost=" + std::to_string(boost) + " min=" + std::to_string(min) + " max=" + std::to_string(max)
                    + " writable=" + std::to_string(writable));
                return false;
            }
            if (same_value_write && !writeval(n.path, min)) return false;
            printf("OK %s original=%ld full=%ld lite=%ld max=%ld\n", n.path.c_str(), min, n.full, n.lite, max);
        }
        return true;
    }
};
// Bounded native subprocess: never leave a hung dumpsys child or block restoration.
static std::string capture(const std::vector<std::string>& args, int seconds = 2, bool cleanup = false) {
    int p[2]; if (pipe2(p, O_CLOEXEC) != 0) return "";
    pid_t pid = fork();
    if (pid < 0) { close(p[0]); close(p[1]); return ""; }
    if (pid == 0) {
        setpgid(0, 0);
        if (p[1] != STDOUT_FILENO) { dup2(p[1], STDOUT_FILENO); close(p[1]); }
        close(p[0]);
        int nullfd = open("/dev/null", O_WRONLY);
        if (nullfd >= 0) {
            if (nullfd != STDERR_FILENO) { dup2(nullfd, STDERR_FILENO); close(nullfd); }
        }
        std::vector<char*> av; for (const auto& a : args) av.push_back(const_cast<char*>(a.c_str())); av.push_back(nullptr);
        execv(av[0], av.data()); _exit(127);
    }
    close(p[1]); fcntl(p[0], F_SETFL, O_NONBLOCK);
    std::string result; long start = monotime(); bool eof = false;
    while (!eof && (!stopping || cleanup) && monotime() - start < seconds) {
        pollfd q{p[0], POLLIN | POLLHUP, 0}; poll(&q, 1, 100);
        char b[8192]; ssize_t r;
        while ((r = read(p[0], b, sizeof(b))) > 0) {
            result.append(b, static_cast<size_t>(r));
            if (result.size() > 4 * 1024 * 1024) { eof = true; result.clear(); break; }
        }
        if (r == 0) eof = true;
    }
    close(p[0]);
    int status = 0;
    bool reaped = false;
    if (eof) for (int i = 0; i < 20; ++i) {
        if (waitpid(pid, &status, WNOHANG) == pid) { reaped = true; break; }
        usleep(10000);
    }
    if (!reaped) { kill(-pid, SIGKILL); kill(pid, SIGKILL); waitpid(pid, &status, 0); }
    if (!eof || !WIFEXITED(status) || WEXITSTATUS(status) != 0) return "";
    return result;
}
// Android's default game frame-rate policy is global. Own it only while an
// eligible foreground game is active, recording the previous value first.
struct FramePolicyIO {
    virtual ~FramePolicyIO() = default;
    virtual std::string get() = 0;
    virtual int resolve() = 0;
    virtual bool toggle(int tx, bool enabled) = 0;
    virtual bool text(const std::string& value) = 0;
};
struct DeviceFramePolicyIO : FramePolicyIO {
    static constexpr const char* property = "debug.graphics.game_default_frame_rate.disabled";
    std::string get() override {
        char value[PROP_VALUE_MAX]{}; __system_property_get(property, value); return value;
    }
    int resolve() override {
        std::string query = "android.app.IGameManagerService.Stub::TRANSACTION_toggleGameDefaultFrameRate";
        auto result = capture({"/system/bin/sh", "-c", "printf '%s\\n' '" + query + "' | /system/bin/app_process -Djava.class.path=" + mod + "/binder_resolver.apk / com.rem01gaming.binderresolver.MainKt"}, 5, true);
        std::istringstream s(result); std::string name, extra; int tx = 0;
        if (!(s >> name >> tx) || name != query || (s >> extra) || tx < 1 || tx > 256) return 0;
        return tx;
    }
    bool toggle(int tx, bool enabled) override {
        auto reply = capture({"/system/bin/service", "call", "game", std::to_string(tx), "i32", enabled ? "1" : "0"}, 3, true);
        return reply.size() < 128 && reply.find("Result: Parcel(") != std::string::npos
            && reply.find("00000000") != std::string::npos && reply.find("Exception") == std::string::npos
            && get() == (enabled ? "false" : "true");
    }
    bool text(const std::string& value) override {
        capture({"/system/bin/setprop", property, value}, 2, true);
        return get() == value;
    }
};
class FramePolicy {
    FramePolicyIO& io;
    std::string journal, boot, original;
    int tx = 0;
    bool active = false, blocked = false;
    static bool enabled(const std::string& v) { return v.empty() || v == "false" || v == "0"; }
    bool save() {
        return atomicfile(journal, boot + "\n" + (original.empty() ? "-" : original) + " "
            + std::to_string(tx) + " " + std::to_string(active) + " " + std::to_string(blocked) + "\n");
    }
public:
    FramePolicy(FramePolicyIO& backend, std::string path, std::string id)
        : io(backend), journal(std::move(path)), boot(std::move(id)) {}
    bool restore() {
        if (!active) return true;
        auto current = io.get();
        if (current == "true") {
            if (!io.toggle(tx, true) || !io.text(original)) { log("FRAME_POLICY RESTORE FAILED"); return false; }
            log("FRAME_POLICY RESTORE original=" + (original.empty() ? std::string("<empty>") : original));
        } else if (current != original) {
            blocked = true; log("FRAME_POLICY YIELD external change=" + current);
        }
        active = false; return save();
    }
    bool recover() {
        if (access(journal.c_str(), F_OK) != 0) return true;
        std::istringstream s(readstr(journal)); std::string id, value, extra; int a = -1, b = -1;
        if (!(s >> id)) { log("FRAME_POLICY INVALID journal"); return false; }
        if (id != boot) return true; // Nonpersistent policy resets across boots.
        if (!(s >> value >> tx >> a >> b) || (s >> extra) || (a != 0 && a != 1) || (b != 0 && b != 1)) return false;
        original = value == "-" ? "" : value;
        if (!enabled(original) || tx < 0 || tx > 256 || (a && tx == 0)) return false;
        if (a && io.resolve() != tx) { log("FRAME_POLICY journal transaction mismatch"); return false; }
        active = a; blocked = b;
        bool ok = restore(); if (ok) blocked = false; return ok;
    }
    bool apply() {
        if (blocked || stopping) return true;
        auto current = io.get();
        if (active) {
            if (current == "true") return true;
            active = false; blocked = true; log("FRAME_POLICY YIELD external writer"); return save();
        }
        if (current == "true" || current == "1") return true; // Already disabled by its owner.
        if (!enabled(current)) { blocked = true; log("FRAME_POLICY unknown original; skip"); return true; }
        if (!tx) tx = io.resolve();
        if (!tx) { blocked = true; save(); log("FRAME_POLICY transaction unavailable; degraded"); return true; }
        original = current; active = true;
        if (!save()) { active = false; return false; }
        if (!io.toggle(tx, false)) { log("FRAME_POLICY APPLY FAILED"); return false; }
        log("FRAME_POLICY APPLY default disabled transaction=" + std::to_string(tx)); return true;
    }
};
struct Scene { std::string package = "NULL"; int pid = 0, uid = 0; bool awake = false, saver = true; };
static Scene scene() {
    Scene out;
    // Query the cheap power state first: when the screen is off no game can
    // be eligible, so skip the large activity dump and pidof entirely.
    auto power = capture({"/system/bin/dumpsys", "power"});
    out.awake = power.find("mWakefulness=Awake") != std::string::npos;
    if (power.find("mSettingBatterySaverEnabled=false") != std::string::npos
        || power.find("mLowPowerMode=false") != std::string::npos) {
        out.saver = false;
    } else if (power.find("mSettingBatterySaverEnabled=true") != std::string::npos
        || power.find("mLowPowerMode=true") != std::string::npos) {
        out.saver = true;
    } else {
        // Fail closed if the saver state cannot be read.
        auto saver = capture({"/system/bin/settings", "get", "global", "low_power"});
        out.saver = saver != "0\n";
    }
    if (!out.awake) return out;
    auto activity = capture({"/system/bin/dumpsys", "activity", "activities"});
    std::istringstream lines(activity); std::string line, fallback;
    while (std::getline(lines, line)) {
        if (line.find("mResumedActivity:") != std::string::npos) fallback = line;
        if (line.find("topResumedActivity=") != std::string::npos && line.find("ActivityRecord{") != std::string::npos) { fallback = line; break; }
    }
    auto slash = fallback.find('/');
    int target_user = -1;
    if (slash != std::string::npos) {
        auto space = fallback.rfind(' ', slash);
        if (space != std::string::npos) {
            std::string candidate = fallback.substr(space + 1, slash - space - 1);
            if (!candidate.empty()) out.package = candidate;
            // Parse optional Android user ID token "u<N>" preceding "<pkg>/...".
            if (space >= 2) {
                auto prev_space = fallback.rfind(' ', space - 1);
                if (prev_space != std::string::npos && prev_space + 2 < space && fallback[prev_space + 1] == 'u') {
                    const std::string utok = fallback.substr(prev_space + 2, space - prev_space - 2);
                    if (!utok.empty() && std::all_of(utok.begin(), utok.end(), [](unsigned char c) { return c >= '0' && c <= '9'; })) {
                        target_user = std::atoi(utok.c_str());
                    }
                }
            }
        }
    }
    if (out.package != "NULL") {
        std::istringstream pids(capture({"/system/bin/pidof", out.package}));
        int cand = 0;
        while (pids >> cand) {
            if (cand <= 0) continue;
            int cand_uid = -1;
            std::istringstream status(readstr("/proc/" + std::to_string(cand) + "/status"));
            while (std::getline(status, line)) {
                if (line.rfind("Uid:", 0) == 0) { std::istringstream u(line.substr(4)); u >> cand_uid; break; }
            }
            if (cand_uid < 0) continue;
            if (out.pid == 0) { out.pid = cand; out.uid = cand_uid; }
            if (target_user >= 0 && cand_uid / 100000 == target_user) {
                out.pid = cand; out.uid = cand_uid; break;
            }
        }
    }
    return out;
}
static bool compatible() {
    auto ok_sdk = [](const std::string& v) { return v == "37" || v == "38"; };
    char sdk[PROP_VALUE_MAX]{};
    __system_property_get("ro.build.version.sdk", sdk);
    if (ok_sdk(sdk)) return true;
    auto captured = capture({"/system/bin/getprop", "ro.build.version.sdk"});
    while (!captured.empty() && (captured.back() == '\n' || captured.back() == '\r' || captured.back() == ' '))
        captured.pop_back();
    return ok_sdk(captured);
}
static bool conflict() {
    for (const auto& id : {"pixel_pubg_uclamp_cp41", "encore", "fas_rs", "fas_rs_pixel_cp41"}) {
        std::string p = "/data/adb/modules/" + std::string(id);
        if (access((p + "/module.prop").c_str(), F_OK) == 0 && access((p + "/disable").c_str(), F_OK) != 0 && access((p + "/remove").c_str(), F_OK) != 0) return true;
    }
    return false;
}
static std::string mod_config_dir() { return cfg; }
#include "fas-rs-observer.h"
// Lightweight critical-thread uclamp.min escort: keeps the top-3 hottest game
// threads off tiny efficiency cores without writing any CPU frequency node.
struct PixelSchedAttr {
    uint32_t size;
    uint32_t sched_policy;
    uint64_t sched_flags;
    int32_t  sched_nice;
    uint32_t sched_priority;
    uint64_t sched_runtime;
    uint64_t sched_deadline;
    uint64_t sched_period;
    uint32_t sched_util_min;
    uint32_t sched_util_max;
};
class ThreadEscort {
    static constexpr uint64_t FLAG_RESET_ON_FORK = 0x01;
    static constexpr uint64_t FLAG_KEEP_ALL = 0x08 | 0x10;
    static constexpr uint64_t FLAG_UCLAMP_MIN = 0x20;
    // Odd sentinel floors avoid colliding with Android PowerHAL / ADPF round hints (256/384/512).
    static constexpr uint32_t SENTINEL_LITE = 257u;
    static constexpr uint32_t SENTINEL_MID = 385u;
    static constexpr uint32_t SENTINEL_HIGH = 513u;
    struct EscortRec { uint32_t orig = 0, applied = 0; uint64_t birth = 0; };
    int current_pid = 0;
    uint64_t current_birth = 0;
    long last_scan = 0;
    bool boosted_any = false;
    std::unordered_map<int, uint64_t> prev_ticks;
    std::unordered_map<int, EscortRec> escorted;

    static bool is_sentinel(uint32_t v) {
        return v == SENTINEL_LITE || v == SENTINEL_MID || v == SENTINEL_HIGH;
    }
    static bool read_tid_stat(int pid, int tid, uint64_t& ticks, uint64_t& birth) {
        std::string text = readstr("/proc/" + std::to_string(pid) + "/task/" + std::to_string(tid) + "/stat");
        auto end = text.rfind(')');
        if (end == std::string::npos) return false;
        std::istringstream fields(text.substr(end + 1));
        std::string skip;
        for (int i = 0; i < 11; ++i) if (!(fields >> skip)) return false;
        uint64_t utime = 0, stime = 0;
        if (!(fields >> utime >> stime)) return false;
        for (int i = 0; i < 6; ++i) if (!(fields >> skip)) return false;
        if (!(fields >> birth)) return false;
        ticks = utime + stime;
        return birth > 0;
    }
    static uint64_t read_tid_birth(int pid, int tid) {
        uint64_t ticks = 0, birth = 0;
        return read_tid_stat(pid, tid, ticks, birth) ? birth : 0;
    }
    static bool get_uclamp_min_normal(int tid, uint32_t& out_min) {
        PixelSchedAttr attr{};
        if (syscall(SYS_sched_getattr, tid, &attr, sizeof(attr), 0) != 0) return false;
        // Skip RT/FIFO/RR/DL threads so audio/binder/SurfaceFlinger priorities are never disturbed.
        if (attr.sched_policy != 0) return false;
        out_min = attr.sched_util_min;
        return true;
    }
    static bool set_uclamp_min(int tid, uint32_t val, bool reset_on_fork = false) {
        PixelSchedAttr attr{};
        attr.size = sizeof(attr);
        attr.sched_flags = FLAG_KEEP_ALL | FLAG_UCLAMP_MIN | (reset_on_fork ? FLAG_RESET_ON_FORK : 0);
        attr.sched_util_min = std::min<uint32_t>(val, 1024);
        if (syscall(SYS_sched_setattr, tid, &attr, 0) == 0) return true;
        if (reset_on_fork) {
            attr.sched_flags = FLAG_KEEP_ALL | FLAG_UCLAMP_MIN;
            return syscall(SYS_sched_setattr, tid, &attr, 0) == 0;
        }
        return false;
    }
    void restore_one(int tid, const EscortRec& rec) {
        if (current_pid <= 0 || read_tid_birth(current_pid, tid) != rec.birth) return;
        uint32_t cur = 0;
        if (get_uclamp_min_normal(tid, cur) && cur == rec.applied) {
            set_uclamp_min(tid, rec.orig, false);
        }
    }
    void sweep_inherited_sentinels(const std::unordered_set<int>* keep_tids) {
        if (!boosted_any || current_pid <= 0 || process_birth(current_pid) != current_birth) return;
        std::string task_dir = "/proc/" + std::to_string(current_pid) + "/task";
        DIR* dir = opendir(task_dir.c_str());
        if (!dir) return;
        while (dirent* ent = readdir(dir)) {
            if (ent->d_name[0] < '0' || ent->d_name[0] > '9') continue;
            int tid = std::atoi(ent->d_name);
            if (tid <= 0) continue;
            if (keep_tids && (keep_tids->count(tid) || escorted.count(tid))) continue;
            uint32_t cur_min = 0;
            if (get_uclamp_min_normal(tid, cur_min) && is_sentinel(cur_min)) {
                set_uclamp_min(tid, 0, false);
            }
        }
        closedir(dir);
    }
public:
    void restore() {
        if (current_pid > 0 && process_birth(current_pid) == current_birth) {
            for (const auto& kv : escorted) restore_one(kv.first, kv.second);
            escorted.clear();
            sweep_inherited_sentinels(nullptr);
        } else {
            escorted.clear();
        }
        prev_ticks.clear();
        current_pid = 0;
        current_birth = 0;
        last_scan = 0;
        boosted_any = false;
    }
    void update(bool active, int pid, bool reduced, int boost_level) {
        if (!active || pid <= 0) { if (current_pid) restore(); return; }
        uint64_t birth = process_birth(pid);
        if (!birth) { if (current_pid) restore(); return; }
        if (pid != current_pid || birth != current_birth) {
            restore();
            current_pid = pid;
            current_birth = birth;
        }
        long now = monotime();
        if (last_scan && now - last_scan < 2) return;
        last_scan = now;
        std::string task_dir = "/proc/" + std::to_string(pid) + "/task";
        DIR* dir = opendir(task_dir.c_str());
        if (!dir) { restore(); return; }
        std::vector<std::pair<uint64_t, int>> deltas;
        std::unordered_map<int, uint64_t> next_ticks, tid_births;
        while (dirent* ent = readdir(dir)) {
            if (ent->d_name[0] < '0' || ent->d_name[0] > '9') continue;
            int tid = std::atoi(ent->d_name);
            if (tid <= 0) continue;
            uint64_t ticks = 0, tbirth = 0;
            if (!read_tid_stat(pid, tid, ticks, tbirth)) continue;
            next_ticks[tid] = ticks;
            tid_births[tid] = tbirth;
            auto it = prev_ticks.find(tid);
            if (it != prev_ticks.end() && ticks > it->second) {
                deltas.push_back({ticks - it->second, tid});
            }
        }
        closedir(dir);
        prev_ticks = std::move(next_ticks);
        std::sort(deltas.begin(), deltas.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
        std::unordered_set<int> top;
        for (size_t i = 0; i < deltas.size() && i < 3; ++i) top.insert(deltas[i].second);
        for (auto it = escorted.begin(); it != escorted.end(); ) {
            auto b_it = tid_births.find(it->first);
            if (!top.count(it->first) || b_it == tid_births.end() || b_it->second != it->second.birth) {
                restore_one(it->first, it->second);
                it = escorted.erase(it);
            } else {
                ++it;
            }
        }
        // Reset only our sentinel uclamp.min if any child thread still inherited it.
        sweep_inherited_sentinels(&top);
        uint32_t target = reduced ? SENTINEL_LITE : (boost_level >= 2 ? SENTINEL_HIGH : SENTINEL_MID);
        for (int tid : top) {
            auto b_it = tid_births.find(tid);
            if (b_it == tid_births.end()) continue;
            auto orig_it = escorted.find(tid);
            if (orig_it == escorted.end()) {
                uint32_t orig = 0;
                if (!get_uclamp_min_normal(tid, orig)) continue;
                if (orig >= target) continue;
                if (set_uclamp_min(tid, target, true)) {
                    escorted[tid] = {orig, target, b_it->second};
                    boosted_any = true;
                }
            } else {
                uint32_t cur = 0;
                if (!get_uclamp_min_normal(tid, cur)) { escorted.erase(orig_it); continue; }
                if (cur != orig_it->second.applied) {
                    // External writer (e.g. ADPF/PowerHAL) took over this thread; yield.
                    escorted.erase(orig_it);
                    continue;
                }
                uint32_t want = std::max(orig_it->second.orig, target);
                if (orig_it->second.applied != want && set_uclamp_min(tid, want, true)) {
                    orig_it->second.applied = want;
                    boosted_any = true;
                }
            }
        }
    }
};

// Steady-state soft uclamp.max power cap on top-app when FPS is comfortably locked.
// Journaled across process crashes, yields immediately to external writers, and always restores on exit.
class SoftUclampCap {
    static constexpr const char* cap_val = "85";
    std::string path, journal, boot;
    bool active = false, blocked = false;
    long steady_since = 0;
    std::string original = "max";

    static std::string read_trim(const std::string& p) {
        std::string s = readstr(p);
        while (!s.empty() && (s.back() == '\n' || s.back() == '\r' || s.back() == ' ')) s.pop_back();
        return s;
    }
    static bool write_text(const std::string& p, const std::string& v) {
        int fd = open(p.c_str(), O_WRONLY | O_TRUNC | O_CLOEXEC);
        if (fd < 0) return false;
        std::string line = v + "\n";
        bool ok = write(fd, line.data(), line.size()) == static_cast<ssize_t>(line.size());
        close(fd);
        return ok;
    }
    static bool is_capped(const std::string& cur) {
        return cur == "85" || cur.rfind("85.", 0) == 0;
    }
    bool save() {
        if (journal.empty()) return true;
        return atomicfile(journal, boot + "\n" + (original.empty() ? "max" : original) + " " + (active ? "1" : "0") + "\n", false);
    }
public:
    SoftUclampCap(std::string journal_path, std::string boot_id,
                  std::string sysfs_path = "/dev/cpuctl/top-app/cpu.uclamp.max")
        : path(std::move(sysfs_path)), journal(std::move(journal_path)), boot(std::move(boot_id)) {}
    bool recover() {
        if (journal.empty() || access(journal.c_str(), F_OK) != 0) return true;
        std::istringstream s(readstr(journal));
        std::string id, orig; int was_active = 0;
        if (!(s >> id >> orig >> was_active) || id != boot) return true;
        if (was_active != 1) return true;
        original = orig.empty() ? "max" : orig;
        active = true;
        return restore();
    }
    bool restore() {
        steady_since = 0;
        if (!active) return true;
        std::string cur = read_trim(path);
        bool ok = true;
        if (is_capped(cur)) {
            if (write_text(path, original) && !is_capped(read_trim(path))) {
                log("UCLAMP_CAP RESTORE " + original);
            } else {
                log("UCLAMP_CAP RESTORE FAILED");
                ok = false;
            }
        } else {
            blocked = true;
            log("UCLAMP_CAP YIELD external=" + cur);
        }
        if (ok) { active = false; save(); }
        return ok;
    }
    void update(bool eligible_steady) {
        if (blocked) {
            std::string cur = read_trim(path);
            if (cur == original || cur == "max") { blocked = false; }
            else return;
        }
        if (!eligible_steady) { restore(); return; }
        long now = monotime();
        if (!steady_since) { steady_since = now; return; }
        if (now - steady_since < 3) return;
        if (active) {
            std::string cur = read_trim(path);
            if (!is_capped(cur)) {
                active = false; blocked = true; steady_since = 0;
                save();
                log("UCLAMP_CAP YIELD external=" + cur);
            }
            return;
        }
        std::string cur = read_trim(path);
        if (cur != "max" && cur != "100" && cur != "100.00") return;
        original = cur;
        active = true;
        if (!save()) { active = false; return; }
        if (write_text(path, cap_val) && is_capped(read_trim(path))) {
            log("UCLAMP_CAP APPLY 85%");
        } else {
            active = false;
            save();
        }
    }
};

// Per-match summary appended on game exit; keeps the last 20 matches.
struct MatchTelemetry {
    bool active = false, charged = false;
    std::string package;
    long start = 0, max_temp = 0, lite_ticks = 0, ticks = 0, fps_samples = 0, target = 0;
    double fps_sum = 0, fps_min = 1e9;
    void update(bool game, bool in_grace, const std::string& pkg, int milli_fps, int target_fps, long temp, bool reduced, bool charging) {
        if (game && (!active || pkg != package)) {
            flush();
            active = true; package = pkg; start = monotime(); max_temp = temp;
            lite_ticks = ticks = fps_samples = target = 0; fps_sum = 0; fps_min = 1e9; charged = false;
        }
        if (!game) {
            if (!in_grace) flush();
            return;
        }
        ++ticks; if (reduced) ++lite_ticks; if (charging) charged = true;
        max_temp = std::max(max_temp, temp);
        if (target_fps > 0) target = target_fps;
        // Skip first 5 seconds of cold launch loading screens for cleaner min/avg FPS.
        if (milli_fps > 0 && monotime() - start >= 5) {
            double fps = milli_fps / 1000.0;
            fps_sum += fps; ++fps_samples; fps_min = std::min(fps_min, fps);
        }
    }
    void flush() {
        if (!active) return;
        active = false;
        long duration = monotime() - start;
        if (duration < 30) return; // ignore launcher bounces and short visits
        std::ostringstream line;
        line.setf(std::ios::fixed); line.precision(1);
        line << "{\"package\":\"" << package << "\",\"duration_s\":" << duration
             << ",\"target_fps\":" << target
             << ",\"avg_fps\":" << (fps_samples ? fps_sum / fps_samples : 0.0)
             << ",\"min_fps\":" << (fps_samples ? fps_min : 0.0)
             << ",\"max_temp_c\":" << max_temp / 10.0
             << ",\"lite_pct\":" << (ticks ? 100.0 * lite_ticks / ticks : 0.0)
             << ",\"charging\":" << (charged ? "true" : "false") << "}";
        const std::string path = cfg + "/match-history.jsonl";
        std::deque<std::string> lines;
        std::istringstream old(readstr(path)); std::string l;
        while (std::getline(old, l)) if (!l.empty()) lines.push_back(l);
        lines.push_back(line.str());
        while (lines.size() > 20) lines.pop_front();
        std::string out; for (auto& x : lines) out += x + "\n";
        atomicfile(path, out, false);
        chmod(path.c_str(), 0644);
        log("MATCH " + line.str());
    }
};
static int selftest() {
    std::string d = "/data/local/tmp/encore-pixel-selftest." + std::to_string(getpid());
    mkdir(d.c_str(), 0700);
    std::string min = d + "/min", max = d + "/max", table = d + "/table";
    atomicfile(min, "100\n"); atomicfile(max, "1000\n"); atomicfile(table, "100 200 400 500 600\n");
    std::vector<Node> nodes{{min, table, max, 400, 200, 600}};
    Requests a(nodes, d + "/journal", "test-boot");
    bool ok = a.preflight(false) && a.apply(false) && number(min) == 400;
    Requests b(nodes, d + "/journal", "test-boot");
    ok &= b.recover() && number(min) == 100; // crash/restart journal recovery.
    ok &= b.apply(true) && number(min) == 200;
    ok &= b.apply(false, 1) && number(min) == 500;
    ok &= b.apply(false, 3) && number(min) == 600;
    ok &= b.apply(false) && number(min) == 400;
    ok &= smooth_thermal_cap(3, 420) == 0;
    ok &= smooth_thermal_cap(0, 410) == 1;
    ok &= smooth_thermal_cap(1, 400) == 2;
    ok &= smooth_thermal_cap(2, 390) == 3;
    ok &= smooth_thermal_cap(0, -1) == 0;
    std::string queuebuffer_offset;
    ok &= elf_queuebuffer_offset("/system/lib64/libgui.so", queuebuffer_offset)
        && queuebuffer_offset.size() > 2 && queuebuffer_offset.rfind("0x", 0) == 0;
    if (!queuebuffer_offset.empty()) fprintf(stderr, "ELF_QUEUEBUFFER_OFFSET %s\n", queuebuffer_offset.c_str());
    writeval(min, 300); ok &= b.restore() && number(min) == 300; // external owner preserved.
    atomicfile(d + "/journal", "test-boot\nbroken\n");
    Requests c(nodes, d + "/journal", "test-boot"); ok &= !c.recover();
    struct FakePolicyIO : FramePolicyIO {
        std::string value; int toggles = 0; bool fail_after_disable = false;
        std::string get() override { return value; }
        int resolve() override { return 37; }
        bool toggle(int tx, bool enabled) override {
            if (tx != 37) return false;
            ++toggles; value = enabled ? "false" : "true";
            return enabled || !fail_after_disable;
        }
        bool text(const std::string& v) override { value = v; return true; }
    } fake;
    FramePolicy f1(fake, d + "/fps-journal", "test-boot");
    ok &= f1.apply() && fake.value == "true";
    FramePolicy f2(fake, d + "/fps-journal", "test-boot");
    ok &= f2.recover() && fake.value.empty(); // Recovery after process death.
    ok &= f2.apply(); fake.value = "false"; int count = fake.toggles;
    ok &= f2.restore() && fake.value == "false" && fake.toggles == count;
    fake.value = "true";
    FramePolicy f3(fake, d + "/fps-user-owned", "test-boot");
    ok &= f3.apply() && f3.restore() && fake.value == "true" && fake.toggles == count;
    fake.value = ""; fake.fail_after_disable = true;
    FramePolicy f4(fake, d + "/fps-failed-reply", "test-boot");
    ok &= !f4.apply() && fake.value == "true";
    FramePolicy f5(fake, d + "/fps-failed-reply", "test-boot");
    ok &= f5.recover() && fake.value.empty();
    fake.fail_after_disable = false;
    atomicfile(d + "/fps-invalid", "test-boot\n- 999 1 0\n");
    FramePolicy f6(fake, d + "/fps-invalid", "test-boot");
    ok &= !f6.recover() && fake.value.empty();
    atomicfile(d + "/fps-before-call", "test-boot\n- 37 1 0\n");
    FramePolicy f7(fake, d + "/fps-before-call", "test-boot");
    count = fake.toggles;
    ok &= f7.recover() && fake.value.empty() && fake.toggles == count;
    atomicfile(d + "/fps-wrong-method", "test-boot\n- 36 1 0\n");
    FramePolicy f8(fake, d + "/fps-wrong-method", "test-boot");
    ok &= !f8.recover() && fake.value.empty() && fake.toggles == count;
    // SoftUclampCap crash recovery test.
    std::string cap_file = d + "/uclamp.max", cap_journal = d + "/cap-journal";
    atomicfile(cap_file, "85.00\n", false);
    atomicfile(cap_journal, "test-boot\nmax 1\n", false);
    SoftUclampCap cap_test(cap_journal, "test-boot", cap_file);
    ok &= cap_test.recover() && readstr(cap_file) == "max\n";
    printf("SELFTEST %s directory=%s\n", ok ? "PASS" : "FAIL", d.c_str()); return ok ? 0 : 1;
}
int main(int argc, char** argv) {
    if (getuid() != 0 || argc < 2) return 2;
    signal(SIGTERM, stop); signal(SIGINT, stop);
    mkdir("/data/adb/.config", 0700);
    mkdir(cfg.c_str(), 0700);
    std::string command = argv[1];
    if (command == "selftest") return selftest();
    Requests requests(make_nodes(), cfg + "/journal", readstr("/proc/sys/kernel/random/boot_id"));
    requests.boot.erase(std::remove(requests.boot.begin(), requests.boot.end(), '\n'), requests.boot.end());
    if (argc == 3 && std::string(argv[1]) == "target-fps") { printf("%d\n", configured_target(argv[2])); return 0; }
    DeviceFramePolicyIO fps_io;
    FramePolicy frame_policy(fps_io, cfg + "/frame-policy-journal", requests.boot);
    // Installation uses a read-only probe while the previous controller may run.
    if (command == "probe") {
        if (!compatible()) {
            char sdk[PROP_VALUE_MAX]{};
            __system_property_get("ro.build.version.sdk", sdk);
            log("PROBE FAILED: incompatible SDK=" + std::string(sdk));
            return 4;
        }
        return requests.preflight(false) ? 0 : 1;
    }
    if (command == "fas-observe") {
        if (!compatible()) return 4;
        if (argc != 3 && argc != 4) return 2;
        char* end = nullptr; long target = strtol(argv[2], &end, 10);
        if (!*argv[2] || *end || target <= 0 || target > INT32_MAX) return 2;
        FrameObserver observer(requests.boot, true);
        for (int i = 0; i < 7 && !stopping; ++i) {
            observer.sample(static_cast<int>(target), true, argc == 4 ? argv[3] : "", requests.cpu_boost_span_khz());
            sleep(2);
        }
        observer.stop(); return 0;
    }
    int lock = open((cfg + "/controller.lock").c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0600);
    if (lock < 0 || flock(lock, LOCK_EX | LOCK_NB) != 0) { fprintf(stderr, "controller lock failed: %s\n", strerror(errno)); return 3; }
    FrameObserver frame_observer(requests.boot);
    SoftUclampCap uclamp_cap(cfg + "/uclamp-cap-journal", requests.boot);
    if (command == "restore") {
        bool frequency_ok = requests.recover();
        bool frame_ok = frame_policy.recover();
        bool cap_ok = uclamp_cap.recover();
        return frequency_ok && frame_ok && cap_ok ? 0 : 1;
    }
    if (!compatible()) { log("Unsupported build; disabled"); return 4; }
    if (command == "probe-write") return requests.preflight(true) ? 0 : 1;
    if (command == "exercise-frame-policy") {
        if (!frame_policy.recover()) return 9;
        bool applied = frame_policy.apply();
        if (applied && !stopping) sleep(2);
        bool restored = frame_policy.restore();
        printf("FRAME_POLICY_EXERCISE applied=%d restored=%d\n", applied, restored);
        return applied && restored ? 0 : 1;
    }
    if (command == "exercise") {
        if (number("/sys/class/power_supply/battery/temp") >= 420 || !requests.recover() || !requests.preflight(false)) return 9;
        bool applied = requests.apply(false);
        if (applied) sleep(2);
        bool restored = requests.restore();
        printf("EXERCISE applied=%d restored=%d\n", applied, restored);
        return applied && restored ? 0 : 1;
    }
    bool observe = command == "observe";
    if (!observe && command != "run") return 2;
    if (!observe && conflict()) { log("Conflict: disable old uclamp / upstream Encore and reboot"); return 5; }
    if (!frame_policy.recover() || !uclamp_cap.recover() || !requests.recover() || !requests.preflight(false)) return 6;
    unlink((cfg + "/request").c_str());
    atomicfile(cfg + "/controller.pid", std::to_string(getpid()) + "\n");
    pid_t parent = getppid();
    pid_t controller_pid = getpid();
    pid_t brain = fork();
    if (brain == 0) {
        prctl(PR_SET_PDEATHSIG, SIGKILL);
        if (getppid() != controller_pid) _exit(127);
        execl((mod + "/bin/encored").c_str(), "encored", "daemon", nullptr); _exit(127);
    }
    if (brain < 0) return 7;
    atomicfile(cfg + "/brain.pid", std::to_string(brain) + "\n");
    bool hot = false; int thermal_cap_state = 3; std::string previous, last_status;
    MatchTelemetry match;
    ThreadEscort escort;
    Scene sc;
    uint64_t cached_game_birth = 0;
    long last_full_scene = 0;
    bool in_game = false;
    bool last_game_fas = false;
    int last_game_pid = 0;
    uint64_t last_game_birth = 0;
    long last_game_seen = 0;
    std::string last_game_pkg;
    while (!stopping && getppid() == parent && access((cfg + "/pause").c_str(), F_OK) != 0 && (observe || access((mod + "/disable").c_str(), F_OK) != 0) && access((mod + "/remove").c_str(), F_OK) != 0 && access((mod + "/update").c_str(), F_OK) != 0) {
        int status; if (waitpid(brain, &status, WNOHANG) == brain) { log("Brain exited; restoring"); brain = -1; break; }
        // Fast-path game process validation:
        // When in game, check /proc/$pid/stat (<0.1ms) every wake-up.
        // Run full dumpsys activity/power check every ~2.0s (time-based so
        // jank-triggered poll wakeups never spam dumpsys) or on PID change.
        bool need_full_scene = !in_game || sc.pid <= 0 || (monotime() - last_full_scene >= 2);
        if (!need_full_scene && sc.pid > 0) {
            uint64_t current_birth = process_birth(sc.pid);
            if (current_birth == 0 || current_birth != cached_game_birth) {
                need_full_scene = true;
            }
        }
        if (need_full_scene) {
            sc = scene();
            cached_game_birth = sc.pid > 0 ? process_birth(sc.pid) : 0;
            last_full_scene = monotime();
            std::ostringstream ss; ss << last_full_scene << ' ' << sc.awake << ' ' << sc.saver << ' ' << sc.package << ' ' << sc.pid << ' ' << sc.uid << '\n';
            if (!atomicfile(cfg + "/scene", ss.str(), false)) break;
        }
        int mode = 0, lite = 0, pid = 0; unsigned uid = 0; std::string pkg;
        std::istringstream request(readstr(cfg + "/request")); request >> mode >> lite >> pkg >> pid >> uid;
        long temp = number("/sys/class/power_supply/battery/temp"), capacity = number("/sys/class/power_supply/battery/capacity");
        // Soft thermal damping: 42.0C - 44.5C operates in GAME_LITE to prevent
        // stock governor frequency spikes from reaching the 45.0C hardware cliff.
        // Charging adds heat: enter the hot cutoff 1 C earlier while plugged in.
        const bool charging = readstr("/sys/class/power_supply/battery/status").rfind("Charging", 0) == 0;
        const long hot_enter = charging ? 435 : 445;
        if (temp >= hot_enter) hot = true; else if (temp >= 0 && temp <= 415) hot = false;
        long heartbeat = number(cfg + "/heartbeat"), now = monotime();
        bool game = mode == 1 && now >= heartbeat && now - heartbeat <= 5 && sc.awake && !sc.saver && pid > 0 && pid == sc.pid && pkg == sc.package && uid == static_cast<unsigned>(sc.uid) && capacity >= 15 && temp >= 0 && temp <= 600 && !hot;
        bool reduced = lite || temp >= 420;
        bool fas_allowed = !observe && access((cfg + "/disable-fas").c_str(), F_OK) != 0;
        bool game_fas = game && fas_allowed && !reduced && temp < 420 && capacity >= 20;
        if (game) {
            last_game_pid = sc.pid;
            last_game_birth = cached_game_birth;
            last_game_pkg = sc.package;
            last_game_seen = now;
            last_game_fas = game_fas;
        }
        // Keep the eBPF frame bridge warm for 3s across brief floating-window /
        // notification-shade focus changes only when FAS was already active.
        bool in_grace = !game && last_game_fas && fas_allowed && sc.awake && !sc.saver && !hot && capacity >= 20 && temp < 420
            && last_game_pid > 0 && (now - last_game_seen <= 3)
            && process_birth(last_game_pid) == last_game_birth;
        match.update(game, in_grace, sc.package, frame_observer.milli_fps(), frame_observer.target_fps(), temp, reduced, charging);
        in_game = game;
        bool fas_eligible = game_fas || in_grace;
        int fas_pid = game ? sc.pid : (in_grace ? last_game_pid : 0);
        const std::string& fas_pkg = game ? sc.package : (in_grace ? last_game_pkg : sc.package);
        int fas_ready = frame_observer.sample(fas_pid, fas_eligible, fas_pkg, requests.cpu_boost_span_khz());
        thermal_cap_state = smooth_thermal_cap(thermal_cap_state, temp);
        int thermal_cap = thermal_cap_state;
        bool advisor_disabled = access((cfg + "/disable-fas-rs-advisor").c_str(), F_OK) == 0;
        const auto* upstream = advisor_disabled ? nullptr : &frame_observer.cpu_requests();
        int derived_boost = requests.derived_boost(upstream);
        int frame_boost = std::min(derived_boost, thermal_cap);
        std::string state = observe ? "OBSERVE" : "RESTORED";
        if (game) state = observe ? (reduced ? "OBSERVE_LITE" : "OBSERVE_GAME") : (reduced ? "GAME_LITE" : "GAME");
        std::ostringstream report; report << state << " package=" << sc.package << " request=" << mode << " temp=" << temp << " capacity=" << capacity << " pid=" << pid << " FAS_READY=" << fas_ready << " FAS_ADVISOR_DISABLED=" << advisor_disabled << " FAS_LEVEL=" << frame_boost;
        if (game && frame_observer.target_fps() > 0) {
            report << " target=" << frame_observer.target_fps() << " fps=" << (frame_observer.milli_fps() / 1000.0);
        }
        report << '\n';
        const std::string status_text = report.str();
        if (status_text != last_status) {
            atomicfile(cfg + "/status", status_text, false);
            last_status = status_text;
        }
        if (state + sc.package != previous) { log(status_text); previous = state + sc.package; }
        if (!observe) {
            bool frequency_ok = game ? requests.apply(reduced, frame_boost, upstream, thermal_cap, frame_observer.milli_fps(), frame_observer.target_fps(), !advisor_disabled) : requests.restore();
            bool escort_enabled = game && frequency_ok && access((cfg + "/disable-thread-escort").c_str(), F_OK) != 0;
            escort.update(escort_enabled, sc.pid, reduced, frame_boost);
            bool steady_cap = game && frequency_ok && !reduced && fas_ready && frame_boost == 0
                && frame_observer.target_fps() > 0
                && frame_observer.milli_fps() >= (frame_observer.target_fps() * 1000 - 500)
                && temp >= 370
                && access((cfg + "/disable-uclamp-cap").c_str(), F_OK) != 0;
            uclamp_cap.update(steady_cap);
            // An opt-out file immediately restores the original frame policy.
            bool high_fps = game && frequency_ok && access((cfg + "/disable-high-fps").c_str(), F_OK) != 0;
            bool frame_ok = high_fps ? frame_policy.apply() : frame_policy.restore();
            if (!frequency_ok) { log("Controller write/restore failure; stopping"); break; }
            if (!frame_ok) { log("FRAME_POLICY degraded; continuing frequency control"); }
        }
        if (game || in_grace) {
            // Event-driven poll on fas-rs pipe: wakes in <1ms on jank flush,
            // otherwise aligned with the 200ms steady-state snapshot rate.
            int fd = frame_observer.wait_fd();
            if (fd >= 0) {
                for (int i = 0; i < 2 && !stopping; ++i) {
                    pollfd p{fd, POLLIN, 0};
                    if (poll(&p, 1, 100) > 0) break;
                }
            } else {
                for (int i = 0; i < 2 && !stopping; ++i) usleep(100000);
            }
        } else {
            // 2.0s standard tick in non-game / idle mode (0 extra idle power)
            for (int i = 0; i < 20 && !stopping; ++i) usleep(100000);
        }
    }
    match.flush();
    escort.restore();
    uclamp_cap.restore();
    if (brain > 0) {
        kill(brain, SIGTERM);
        for (int i = 0; i < 20; ++i) { if (waitpid(brain, nullptr, WNOHANG) == brain) { brain = -1; break; } usleep(100000); }
        if (brain > 0) { kill(brain, SIGKILL); waitpid(brain, nullptr, 0); }
    }
    bool ok = requests.restore();
    ok = frame_policy.restore() && ok;
    atomicfile(cfg + "/status", ok ? "STOPPED restored\n" : "STOPPED RESTORE_FAILED\n");
    unlink((cfg + "/controller.pid").c_str()); unlink((cfg + "/brain.pid").c_str());
    return ok ? 0 : 8;
}

