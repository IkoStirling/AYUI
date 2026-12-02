#include "AYUI/Clipboard.h"

#if !defined(_WIN32)

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cerrno>
#include <codecvt>
#include <fcntl.h>
#include <locale>
#include <spawn.h>
#include <stdexcept>
#include <string>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

extern char** environ;

namespace ayt::ui {
namespace {

std::string toUtf8(const std::wstring& text) {
    try {
        std::wstring_convert<std::codecvt_utf8<wchar_t>> converter;
        return converter.to_bytes(text);
    } catch (const std::range_error&) {
        return {};
    }
}

bool fromUtf8(const std::string& text, std::wstring& out) {
    try {
        std::wstring_convert<std::codecvt_utf8<wchar_t>> converter;
        out = converter.from_bytes(text);
        return true;
    } catch (const std::range_error&) {
        out.clear();
        return false;
    }
}

struct CommandSpec {
    std::vector<std::string> writeArgs;
    std::vector<std::string> readArgs;
};

// Convert a vector<string> to the (char* const*) shape posix_spawnp wants.
// The storage must outlive posix_spawnp; we hand-build a vector<char*>
// that points into the args' c_str() and a trailing nullptr. Returns
// false if the args contained an embedded NUL — posix_spawnp would silently
// truncate the argument, which we refuse.
std::vector<char*> toArgv(const std::vector<std::string>& args,
                          bool& ok) {
    std::vector<char*> out;
    out.reserve(args.size() + 1);
    for (const auto& s : args) {
        if (s.find('\0') != std::string::npos) {
            ok = false;
            return {};
        }
        out.push_back(const_cast<char*>(s.c_str()));
    }
    out.push_back(nullptr);
    ok = true;
    return out;
}

std::vector<CommandSpec> clipboardCommands() {
#if defined(__APPLE__)
    return {{{"pbcopy"}, {"pbpaste"}}};
#else
    std::vector<CommandSpec> commands;
    if (std::getenv("WAYLAND_DISPLAY") != nullptr) {
        commands.push_back({{"wl-copy", "--type", "text/plain;charset=utf-8"},
            {"wl-paste", "--no-newline", "--type", "text/plain"}});
    }
    commands.push_back({{"xclip", "-selection", "clipboard", "-in"},
        {"xclip", "-selection", "clipboard", "-out"}});
    commands.push_back({{"xsel", "--clipboard", "--input"},
        {"xsel", "--clipboard", "--output"}});
    return commands;
#endif
}

// Spawn the program in args[0]. The child reads the pipe on stdin when
// toChild is true, or writes to stdout otherwise. Return the other end
// to the parent.
pid_t spawnWithPipe(const std::vector<std::string>& args,
                    bool toChild, int& parentFd) {
    parentFd = -1;
    if (args.empty()) return -1;
    bool argsOk = false;
    std::vector<char*> argv = toArgv(args, argsOk);
    if (!argsOk) return -1;

    int pipeFds[2] = {-1, -1};
    if (::pipe(pipeFds) != 0) return -1;

    posix_spawn_file_actions_t actions;
    if (::posix_spawn_file_actions_init(&actions) != 0) {
        ::close(pipeFds[0]);
        ::close(pipeFds[1]);
        return -1;
    }
    const int childEnd = pipeFds[toChild ? 0 : 1];
    const int parentEnd = pipeFds[toChild ? 1 : 0];
    const int childStream = toChild ? STDIN_FILENO : STDOUT_FILENO;
    // Open the child's stderr in the child, without a parent descriptor.
    const bool prepared =
        ::posix_spawn_file_actions_addclose(&actions, parentEnd) == 0
        && ::posix_spawn_file_actions_adddup2(&actions, childEnd, childStream) == 0
        && (childEnd == childStream
            || ::posix_spawn_file_actions_addclose(&actions, childEnd) == 0)
        && ::posix_spawn_file_actions_addopen(
            &actions, STDERR_FILENO, "/dev/null", O_WRONLY, 0) == 0;

    pid_t pid = -1;
    const bool spawned = prepared && ::posix_spawnp(
        &pid, argv.front(), &actions, nullptr, argv.data(), environ) == 0;
    ::posix_spawn_file_actions_destroy(&actions);

    ::close(childEnd);
    if (!spawned) {
        ::close(parentEnd);
        return -1;
    }
    parentFd = parentEnd;
    return pid;
}

bool helperSucceeded(pid_t pid) {
    int status = 0;
    while (::waitpid(pid, &status, 0) < 0) {
        if (errno != EINTR) return false;
    }
    return WIFEXITED(status) && WEXITSTATUS(status) == 0;
}

class PosixClipboard final : public IClipboard {
public:
    bool setText(const std::wstring& text) override {
        const std::string utf8 = toUtf8(text);
        if (!text.empty() && utf8.empty()) return false;
        for (const CommandSpec& cmd : clipboardCommands()) {
            int parentFd = -1;
            pid_t pid = spawnWithPipe(cmd.writeArgs, /*toChild=*/true, parentFd);
            if (pid < 0 || parentFd < 0) continue;
            size_t written = 0;
            if (!utf8.empty()) {
                while (written < utf8.size()) {
                    const ssize_t n = ::write(parentFd,
                        utf8.data() + written, utf8.size() - written);
                    if (n <= 0) {
                        if (n < 0 && errno == EINTR) continue;
                        break;
                    }
                    written += static_cast<size_t>(n);
                }
            }
            ::close(parentFd);
            const bool succeeded = helperSucceeded(pid);
            if (written == utf8.size() && succeeded) return true;
        }
        return false;
    }

    bool getText(std::wstring& out) override {
        out.clear();
        constexpr size_t kMaxClipboardBytes = 16u * 1024u * 1024u;
        for (const CommandSpec& cmd : clipboardCommands()) {
            int parentFd = -1;
            pid_t pid = spawnWithPipe(cmd.readArgs, /*toChild=*/false, parentFd);
            if (pid < 0 || parentFd < 0) continue;
            std::string bytes;
            char buffer[4096];
            while (bytes.size() < kMaxClipboardBytes) {
                const ssize_t n = ::read(parentFd, buffer, sizeof(buffer));
                if (n == 0) break;
                if (n < 0) {
                    if (errno == EINTR) continue;
                    break;
                }
                bytes.append(buffer, static_cast<size_t>(n));
            }
            const bool overflow = bytes.size() >= kMaxClipboardBytes;
            ::close(parentFd);

            if (helperSucceeded(pid) && !overflow && !bytes.empty()
                && fromUtf8(bytes, out)) return true;
            out.clear();
        }
        return false;
    }
};

} // namespace

IClipboard* createPosixClipboard() { return new PosixClipboard(); }

} // namespace ayt::ui

#endif
