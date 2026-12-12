// Copyright 2026 Pixel adaptation contributors. Apache-2.0.
// Pipe-only adapter to the separate GPL fas-rs process. No upstream code is linked here.
#include "fas-rs-protocol.h"
#include <algorithm>
inline uint64_t process_birth(int pid) {
    if (pid <= 0) return 0;
    std::string text = readstr("/proc/" + std::to_string(pid) + "/stat");
    auto end = text.rfind(')'); if (end == std::string::npos) return 0;
    std::istringstream fields(text.substr(end + 1)); std::string value;
    for (int i = 0; i < 19; ++i) if (!(fields >> value)) return 0;
    uint64_t start = 0; fields >> start; return start;
}
// Optional per-game mode: "<package> powersave|balance|performance" lines in
// fas-modes.conf. Mapped to the upstream margin (FPS below target tolerated).
inline std::string fas_margin(const std::string& package) {
    std::istringstream lines(readstr(mod_config_dir() + "/fas-modes.conf"));
    std::string line;
    while (std::getline(lines, line)) {
        std::istringstream f(line); std::string pkg, mode;
        if (!(f >> pkg >> mode) || pkg[0] == '#' || pkg != package) continue;
        if (mode == "powersave") return "3.0";
        if (mode == "performance") return "0.0";
        return "1.0";
    }
    return "1.0";
}
class FrameObserver {
    int pipefd = -1, game_pid = 0, helper = -1, user_target = 0;
    int current_target = 0, current_milli_fps = 0;
    uint64_t game_start = 0, sequence = 0, last_stamp = 0, started_ms = 0, retry_after = 0;
    unsigned failures = 0;
    bool verbose = false, data_ready = false;
    std::string pending, mode_sig, targets_sig;
    std::map<int, long> requested;
    static std::string file_sig(const std::string& path) {
        struct stat st{};
        if (stat(path.c_str(), &st) != 0) return "";
        return std::to_string(st.st_ino) + ":" + std::to_string(st.st_size) + ":"
            + std::to_string(st.st_mtim.tv_sec) + ":" + std::to_string(st.st_mtim.tv_nsec);
    }
    static uint64_t nowms() {
        timespec t{}; clock_gettime(CLOCK_MONOTONIC, &t);
        return static_cast<uint64_t>(t.tv_sec) * 1000 + t.tv_nsec / 1000000;
    }
    static uint64_t birth(int pid) {
        return process_birth(pid);
    }
    void clean() {
        if (helper > 0) {
            kill(helper, SIGTERM);
            bool done = false;
            for (int i = 0; i < 30; ++i) {
                int status = 0;
                pid_t result = waitpid(helper, &status, WNOHANG);
                if (result == helper || (result < 0 && errno == ECHILD)) { done = true; break; }
                usleep(10000);
            }
            if (!done) { kill(helper, SIGKILL); waitpid(helper, nullptr, 0); }
        }
        helper = -1;
        if (pipefd >= 0) close(pipefd);
        pipefd = -1; game_pid = 0; game_start = sequence = last_stamp = started_ms = 0;
        current_target = 0; current_milli_fps = 0; data_ready = false;
        pending.clear(); requested.clear();
    }
    void fail(const std::string& reason) {
        clean();
        ++failures;
        uint64_t delay = std::min<uint64_t>(1000ULL << std::min(failures - 1, 5u), 30000);
        retry_after = nowms() + delay;
        log(reason + "; retry in " + std::to_string(delay) + "ms");
    }
    bool start(int pid, const std::string& package) {
        const std::string binary = mod + "/bin/pixel-fas-rs-bridge";
        if (access(binary.c_str(), X_OK) != 0) { log("FASRS missing bridge"); return false; }
        game_start = birth(pid); if (!game_start) return false;
        int fds[2]; if (pipe2(fds, O_CLOEXEC) != 0) return false;
        user_target = configured_target(package);
        mode_sig = file_sig(mod_config_dir() + "/fas-modes.conf");
        targets_sig = file_sig(mod_config_dir() + "/fas-rs-targets.json");
        const std::string pid_text = std::to_string(pid), start_text = std::to_string(game_start), target_text = std::to_string(user_target);
        const std::string margin_text = fas_margin(package);
        const pid_t parent = getpid();
        helper = fork();
        if (helper == 0) {
            prctl(PR_SET_PDEATHSIG, SIGKILL);
            if (getppid() != parent) _exit(127);
            close(fds[0]);
            if (fds[1] != STDOUT_FILENO) { dup2(fds[1], STDOUT_FILENO); close(fds[1]); }
            setenv("PIXEL_FAS_MARGIN", margin_text.c_str(), 1);
            execl(binary.c_str(), binary.c_str(), pid_text.c_str(), start_text.c_str(), package.c_str(), target_text.c_str(), nullptr);
            _exit(127);
        }
        close(fds[1]);
        if (helper < 0) { close(fds[0]); return false; }
        pipefd = fds[0]; fcntl(pipefd, F_SETFL, O_NONBLOCK);
        game_pid = pid;
        started_ms = nowms();
        log("FASRS helper started pid=" + std::to_string(helper) + " game=" + package);
        return true;
    }
public:
    explicit FrameObserver(std::string, bool log_samples = false) : verbose(log_samples) {}
    ~FrameObserver() { clean(); }
    void stop() { clean(); failures = 0; retry_after = 0; }
    const std::map<int, long>& cpu_requests() const { return requested; }
    int target_fps() const { return current_target; }
    int milli_fps() const { return current_milli_fps; }
    bool ready() const { return data_ready; }
    int wait_fd() const { return pipefd; }
    int sample(int pid, bool eligible, const std::string& package = "", long = 0) {
        if (!eligible || pid <= 0) { stop(); return 0; }
        if (game_pid && (game_pid != pid || birth(pid) != game_start
            || configured_target(package) != user_target
            || file_sig(mod_config_dir() + "/fas-modes.conf") != mode_sig
            || file_sig(mod_config_dir() + "/fas-rs-targets.json") != targets_sig)) stop();
        if (helper < 0) {
            if (nowms() < retry_after) return 0;
            if (!start(pid, package)) { fail("FASRS helper start failed"); return 0; }
        }
        int status = 0;
        if (waitpid(helper, &status, WNOHANG) == helper) {
            helper = -1;
            fail("FASRS helper exited status=" + std::to_string(status)); return 0;
        }
        bool failed = false; size_t bytes = 0; char buffer[4096];
        for (;;) {
            ssize_t n = read(pipefd, buffer, sizeof(buffer));
            if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) break;
            if (n < 0 && errno == EINTR) continue;
            if (n <= 0) { failed = true; break; }
            bytes += n; if (bytes > 65536) { failed = true; break; }
            pending.append(buffer, n);
            size_t end;
            while ((end = pending.find('\n')) != std::string::npos) {
                std::string line = pending.substr(0, end); pending.erase(0, end + 1);
                FasRsSnapshot snapshot;
                // Old queued records are expected on a two-second parent loop.
                // Identity/protocol failures cannot become frequency requests.
                if (!parse_fas_rs(line, pid, game_start, nowms(), sequence, snapshot)) continue;
                sequence = snapshot.sequence; last_stamp = snapshot.stamp;
                failures = 0; retry_after = 0;
                data_ready = snapshot.ready;
                requested = snapshot.ready ? snapshot.cpu : std::map<int, long>{};
                current_target = snapshot.ready ? snapshot.target : 0;
                current_milli_fps = snapshot.ready ? snapshot.milli_fps : 0;
                if (verbose) fprintf(stderr, "FASRS_SAMPLE target=%d fps=%.3f ready=%d requests=%zu\n", snapshot.target, snapshot.milli_fps / 1000.0, snapshot.ready, requested.size());
            }
            if (pending.size() > 4096) { failed = true; break; }
        }
        if (failed) { fail("FASRS pipe failed"); return 0; }
        uint64_t now = nowms();
        if ((!last_stamp && now - started_ms > 1500) || (last_stamp && (now < last_stamp || now - last_stamp > 1500))) {
            fail("FASRS data timed out; baseline only");
            return 0;
        }
        return data_ready ? 1 : 0;
    }
};
