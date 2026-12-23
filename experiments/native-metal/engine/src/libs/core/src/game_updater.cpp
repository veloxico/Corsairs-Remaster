#include "game_updater.h"

#ifdef __APPLE__
#import <Foundation/Foundation.h>
#include <algorithm>
#include <array>
#include <cctype>
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <memory>
#include <mutex>
#include <spawn.h>
#include <string_view>
#include <sys/stat.h>
#include <sys/wait.h>
#include <sys/xattr.h>
#include <thread>
#include <unistd.h>
#include <vector>

extern "C" int _NSGetExecutablePath(char *buffer, uint32_t *size);
extern char **environ;
#endif

namespace storm::game_updater
{

#ifdef __APPLE__
namespace
{

// Keep the branch in step with UPDATE_BRANCH in update-corsairs.sh.
constexpr const char *kDefaultCheckUrl = "https://api.github.com/repos/veloxico/Corsairs-Remaster/commits/combat-fixes";
constexpr const char *kDefaultAppPath = "/Applications/Corsairs Remaster.app";

struct UpdaterState
{
    std::mutex mutex;
    bool started = false;
    bool checking = false;
    std::string result;
};

struct BuildIdentity
{
    std::string commit;
    std::string base;
    std::string tree;
    std::vector<std::string> ancestors;
};

std::shared_ptr<UpdaterState> SharedState()
{
    static auto *state = new std::shared_ptr<UpdaterState>(std::make_shared<UpdaterState>());
    return *state;
}

bool IsLowerHex40(const std::string &s)
{
    if (s.size() != 40)
        return false;
    for (unsigned char c : s)
    {
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f')))
            return false;
    }
    return true;
}

std::string NormalizeHex40(std::string s)
{
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back())))
        s.pop_back();
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front())))
        s.erase(s.begin());
    for (char &c : s)
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return IsLowerHex40(s) ? s : std::string{};
}

std::filesystem::path ExecutablePath()
{
    std::array<char, 4096> raw{};
    auto size = static_cast<uint32_t>(raw.size());
    if (_NSGetExecutablePath(raw.data(), &size) != 0)
        return {};
    std::error_code ec;
    auto canonical = std::filesystem::weakly_canonical(raw.data(), ec);
    return ec ? std::filesystem::path(raw.data()) : canonical;
}

std::filesystem::path FindBuildInfoPath(const std::filesystem::path &exe_path)
{
    std::error_code ec;
    if (!exe_path.empty())
    {
        const auto in_bundle = exe_path.parent_path().parent_path() / "Resources/build-info.json";
        if (std::filesystem::is_regular_file(in_bundle, ec))
            return in_bundle;
    }
    const auto in_cwd = std::filesystem::current_path(ec) / "build-info.json";
    if (!ec && std::filesystem::is_regular_file(in_cwd, ec))
        return in_cwd;
    const auto installed = std::filesystem::path(kDefaultAppPath) / "Contents/Resources/build-info.json";
    if (std::filesystem::is_regular_file(installed, ec))
        return installed;
    return {};
}

BuildIdentity LoadBuildIdentity()
{
    BuildIdentity info;
    info.commit = CompiledGitCommit();
    info.base = CompiledGitBase();
    info.tree = CompiledGitTree();

    const auto info_path = FindBuildInfoPath(ExecutablePath());
    if (!info_path.empty())
    {
        std::ifstream in(info_path, std::ios::binary);
        if (in)
        {
            std::string raw((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
            if (!raw.empty() && raw.size() <= 256 * 1024)
            {
                @autoreleasepool
                {
                    NSData *data = [NSData dataWithBytes:raw.data() length:raw.size()];
                    id parsed = [NSJSONSerialization JSONObjectWithData:data options:0 error:nil];
                    if ([parsed isKindOfClass:[NSDictionary class]])
                    {
                        NSDictionary *dict = parsed;
                        id c = dict[@"git_commit"];
                        if ([c isKindOfClass:[NSString class]])
                        {
                            auto norm = NormalizeHex40([(NSString *)c UTF8String]);
                            if (!norm.empty())
                                info.commit = std::move(norm);
                        }
                        id b = dict[@"git_base"];
                        if ([b isKindOfClass:[NSString class]])
                        {
                            auto norm = NormalizeHex40([(NSString *)b UTF8String]);
                            if (!norm.empty())
                                info.base = std::move(norm);
                        }
                        id t = dict[@"git_tree"];
                        if ([t isKindOfClass:[NSString class]])
                        {
                            auto norm = NormalizeHex40([(NSString *)t UTF8String]);
                            if (!norm.empty())
                                info.tree = std::move(norm);
                        }
                        id anc = dict[@"ancestors"];
                        if ([anc isKindOfClass:[NSArray class]])
                        {
                            for (id item in (NSArray *)anc)
                            {
                                if ([item isKindOfClass:[NSString class]])
                                {
                                    auto norm = NormalizeHex40([(NSString *)item UTF8String]);
                                    if (!norm.empty())
                                        info.ancestors.push_back(std::move(norm));
                                }
                            }
                        }
                    }
                }
            }
        }
    }
    if (!info.commit.empty() && std::find(info.ancestors.begin(), info.ancestors.end(), info.commit) == info.ancestors.end())
        info.ancestors.push_back(info.commit);
    if (!info.base.empty() && std::find(info.ancestors.begin(), info.ancestors.end(), info.base) == info.ancestors.end())
        info.ancestors.push_back(info.base);
    return info;
}

const BuildIdentity &CachedBuildIdentity()
{
    static const BuildIdentity *identity = new BuildIdentity(LoadBuildIdentity());
    return *identity;
}

std::string ResolveCheckUrl()
{
    if (const char *override_url = std::getenv("CORSAIRS_UPDATE_CHECK_URL"))
    {
        std::string url(override_url);
        if (url.rfind("https://", 0) == 0 || url.rfind("http://127.0.0.1:", 0) == 0)
            return url;
    }
    return kDefaultCheckUrl;
}

std::string Fetch(const std::string &url, const char *accept, size_t limit)
{
    int pipe_fds[2] = {-1, -1};
    if (pipe(pipe_fds) != 0)
        return {};

    posix_spawn_file_actions_t actions;
    posix_spawn_file_actions_init(&actions);
    posix_spawn_file_actions_addclose(&actions, pipe_fds[0]);
    posix_spawn_file_actions_adddup2(&actions, pipe_fds[1], STDOUT_FILENO);
    posix_spawn_file_actions_addclose(&actions, pipe_fds[1]);
    posix_spawn_file_actions_addopen(&actions, STDERR_FILENO, "/dev/null", O_WRONLY, 0);

    std::string curl_path = "/usr/bin/curl";
    std::string arg_flags = "-fsSL";
    std::string arg_ct_flag = "--connect-timeout";
    std::string arg_ct_val = "5";
    std::string arg_mt_flag = "--max-time";
    std::string arg_mt_val = "10";
    std::string arg_h = "-H";
    std::string arg_accept = std::string("Accept: ") + accept;
    std::string arg_ua = "User-Agent: Corsairs-Remaster";
    std::string arg_url = url;

    char *argv[] = {
        curl_path.data(),
        arg_flags.data(),
        arg_ct_flag.data(),
        arg_ct_val.data(),
        arg_mt_flag.data(),
        arg_mt_val.data(),
        arg_h.data(),
        arg_accept.data(),
        arg_h.data(),
        arg_ua.data(),
        arg_url.data(),
        nullptr,
    };

    pid_t pid = -1;
    const int rc = posix_spawn(&pid, curl_path.c_str(), &actions, nullptr, argv, environ);
    posix_spawn_file_actions_destroy(&actions);
    close(pipe_fds[1]);

    if (rc != 0)
    {
        close(pipe_fds[0]);
        return {};
    }

    std::string output;
    std::array<char, 4096> buf{};
    for (;;)
    {
        const ssize_t n = read(pipe_fds[0], buf.data(), buf.size());
        if (n < 0 && errno == EINTR)
            continue;
        if (n <= 0)
            break;
        if (output.size() <= limit)
            output.append(buf.data(), static_cast<std::size_t>(n));
    }
    close(pipe_fds[0]);

    int status = 0;
    while (waitpid(pid, &status, 0) < 0)
        if (errno != EINTR)
            return {};
    if (!WIFEXITED(status) || WEXITSTATUS(status) != 0 || output.size() > limit)
        return {};
    return output;
}

std::string FetchRemoteCommitSha(const std::string &url)
{
    return NormalizeHex40(Fetch(url, "application/vnd.github.sha", 256));
}

bool FetchRemoteCommitAndTree(const std::string &url, std::string &out_commit, std::string &out_tree)
{
    out_commit.clear();
    out_tree.clear();
    const std::string json_url = (url.find('?') == std::string::npos) ? (url + "?per_page=1") : url;
    const auto body = Fetch(json_url, "application/vnd.github+json", 1024 * 1024);
    if (!body.empty())
    {
        @autoreleasepool
        {
            NSData *data = [NSData dataWithBytes:body.data() length:body.size()];
            id parsed = [NSJSONSerialization JSONObjectWithData:data options:0 error:nil];
            if ([parsed isKindOfClass:[NSDictionary class]])
            {
                NSDictionary *dict = parsed;
                id sha = dict[@"sha"];
                if ([sha isKindOfClass:[NSString class]])
                    out_commit = NormalizeHex40([(NSString *)sha UTF8String]);
                id commit_obj = dict[@"commit"];
                if ([commit_obj isKindOfClass:[NSDictionary class]])
                {
                    id tree_obj = ((NSDictionary *)commit_obj)[@"tree"];
                    if ([tree_obj isKindOfClass:[NSDictionary class]])
                    {
                        id tsha = ((NSDictionary *)tree_obj)[@"sha"];
                        if ([tsha isKindOfClass:[NSString class]])
                            out_tree = NormalizeHex40([(NSString *)tsha UTF8String]);
                    }
                }
            }
        }
    }
    if (!out_commit.empty())
        return true;
    out_commit = FetchRemoteCommitSha(url);
    return !out_commit.empty();
}

std::string CompareStatus(const std::string &repo_api_prefix, const std::string &base_sha, const std::string &head_sha)
{
    if (base_sha.empty() || head_sha.empty())
        return {};
    const auto compare_url = repo_api_prefix + "/compare/" + base_sha + "..." + head_sha + "?per_page=1";
    const auto body = Fetch(compare_url, "application/vnd.github+json", 1024 * 1024);
    if (body.empty())
        return {};

    @autoreleasepool
    {
        NSData *data = [NSData dataWithBytes:body.data() length:body.size()];
        id result = [NSJSONSerialization JSONObjectWithData:data options:0 error:nil];
        if (![result isKindOfClass:[NSDictionary class]])
            return {};
        NSDictionary *comparison = result;
        id status = comparison[@"status"];
        if ([status isKindOfClass:[NSString class]])
            return std::string([(NSString *)status UTF8String]);
    }
    return {};
}

std::string QueryStatus(const std::string &url)
{
    const auto info = LoadBuildIdentity();
    if (info.commit.empty() && info.tree.empty())
        return "error";

    std::string remote;
    std::string remote_tree;
    if (!FetchRemoteCommitAndTree(url, remote, remote_tree))
        return "error";

    if ((!info.commit.empty() && remote == info.commit) || (!info.base.empty() && remote == info.base))
        return "up_to_date";
    if (!info.tree.empty() && !remote_tree.empty() && remote_tree == info.tree)
        return "up_to_date";
    if (std::find(info.ancestors.begin(), info.ancestors.end(), remote) != info.ancestors.end())
        return "up_to_date";

    const auto commits = url.rfind("/commits/");
    if (commits == std::string::npos)
        return "error";
    const auto repo_prefix = url.substr(0, commits);

    std::string status = CompareStatus(repo_prefix, info.commit, remote);
    if (status.empty() && !info.base.empty() && info.base != info.commit)
        status = CompareStatus(repo_prefix, info.base, remote);

    if (status == "ahead")
        return "available:" + remote.substr(0, 7);
    if (status == "behind" || status == "identical")
        return "up_to_date";
    return "error";
}

std::filesystem::path ResolveUserDir()
{
    if (const char *override_dir = std::getenv("CORSAIRS_USER_DIR"))
    {
        if (override_dir[0] != '\0')
            return std::filesystem::path(override_dir);
    }
    const char *home = std::getenv("HOME");
    if (home == nullptr || home[0] == '\0')
        return {};
    return std::filesystem::path(home) / "Library/Application Support/Iddictive Corsairs";
}

std::filesystem::path FindBundledUpdaterScript(const std::filesystem::path &exe_path)
{
    std::error_code ec;
    if (!exe_path.empty())
    {
        const auto macos_dir = exe_path.parent_path();
        const auto contents_dir = macos_dir.parent_path();
        const auto in_bundle = contents_dir / "Resources/update-corsairs.sh";
        if (std::filesystem::is_regular_file(in_bundle, ec))
            return in_bundle;

        // Dev cache fallback: experiments/native-metal/.cache/CorsairsMetal.app/Contents/MacOS/metal-engine
        const auto bundle_dir = contents_dir.parent_path();
        const auto dev_script = bundle_dir.parent_path().parent_path() / "update-corsairs.sh";
        if (std::filesystem::is_regular_file(dev_script, ec))
            return dev_script;
    }
    const auto installed = std::filesystem::path(kDefaultAppPath) / "Contents/Resources/update-corsairs.sh";
    if (std::filesystem::is_regular_file(installed, ec))
        return installed;
    return {};
}

std::filesystem::path ResolveTargetAppPath(const std::filesystem::path &exe_path)
{
    std::error_code ec;
    if (!exe_path.empty())
    {
        const auto contents_dir = exe_path.parent_path().parent_path();
        const auto bundle_dir = contents_dir.parent_path();
        const auto plist = contents_dir / "Info.plist";
        if (bundle_dir.extension() == ".app" && std::filesystem::is_regular_file(plist, ec))
        {
            std::ifstream stream(plist, std::ios::binary);
            std::string content((std::istreambuf_iterator<char>(stream)), std::istreambuf_iterator<char>());
            if (content.find("us.iddictive.corsairs") != std::string::npos)
                return bundle_dir;
        }
    }
    return std::filesystem::path(kDefaultAppPath);
}

std::string ShellSingleQuote(const std::string &value)
{
    std::string quoted = "'";
    for (char c : value)
    {
        if (c == '\'')
            quoted += "'\\''";
        else
            quoted.push_back(c);
    }
    quoted.push_back('\'');
    return quoted;
}

bool AtomicWriteExecutable(const std::filesystem::path &dest, const std::string &content)
{
    const auto tmp = dest.parent_path() / (dest.filename().string() + ".tmp." + std::to_string(getpid()));
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        if (!out)
            return false;
        out.write(content.data(), static_cast<std::streamsize>(content.size()));
        out.flush();
        if (!out)
        {
            std::error_code ec;
            std::filesystem::remove(tmp, ec);
            return false;
        }
    }
    if (chmod(tmp.c_str(), 0755) != 0)
    {
        std::error_code ec;
        std::filesystem::remove(tmp, ec);
        return false;
    }
    (void)removexattr(tmp.c_str(), "com.apple.quarantine", 0);
    std::error_code ec;
    std::filesystem::rename(tmp, dest, ec);
    if (ec)
    {
        std::filesystem::remove(tmp, ec);
        return false;
    }
    (void)removexattr(dest.c_str(), "com.apple.quarantine", 0);
    return true;
}

} // namespace

const char *InstalledGitCommit()
{
    return CachedBuildIdentity().commit.c_str();
}

const char *InstalledGitBase()
{
    return CachedBuildIdentity().base.c_str();
}

std::string CheckStatus(bool force_refresh)
{
    auto state = SharedState();
    {
        std::lock_guard<std::mutex> lock(state->mutex);
        if (state->checking)
            return "checking";
        if (state->started && !force_refresh)
            return state->result;
        state->started = true;
        state->checking = true;
    }

    std::thread([state, url = ResolveCheckUrl()]() {
        auto result = QueryStatus(url);
        std::lock_guard<std::mutex> lock(state->mutex);
        state->result = std::move(result);
        state->checking = false;
    }).detach();
    return "checking";
}

bool LaunchUpdater()
{
    const auto exe_path = ExecutablePath();
    const auto source_script = FindBundledUpdaterScript(exe_path);
    const auto user_dir = ResolveUserDir();
    if (source_script.empty() || user_dir.empty())
        return false;

    std::error_code ec;
    const auto updater_dir = user_dir / "updater";
    std::filesystem::create_directories(updater_dir, ec);
    if (ec)
        return false;

    std::ifstream in(source_script, std::ios::binary);
    if (!in)
        return false;
    const std::string script_bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    if (script_bytes.empty())
        return false;

    const auto detached_script = updater_dir / "update-corsairs.sh";
    if (!AtomicWriteExecutable(detached_script, script_bytes))
        return false;

    const auto target_app = ResolveTargetAppPath(exe_path);
    const std::string command_wrapper =
        "#!/bin/bash\n"
        "exec /bin/bash " +
        ShellSingleQuote(detached_script.string()) + " --wait-pid " + std::to_string(getpid()) + " --app " +
        ShellSingleQuote(target_app.string()) + "\n";

    const auto command_file = updater_dir / "update-corsairs.command";
    if (!AtomicWriteExecutable(command_file, command_wrapper))
        return false;

    if (const char *dry = std::getenv("CORSAIRS_UPDATER_NO_TERMINAL"); dry != nullptr && std::strcmp(dry, "1") == 0)
        return true;

    std::string open_path = "/usr/bin/open";
    std::string arg_a = "-a";
    std::string arg_term = "Terminal";
    std::string arg_file = command_file.string();
    char *argv[] = {open_path.data(), arg_a.data(), arg_term.data(), arg_file.data(), nullptr};

    pid_t pid = -1;
    if (posix_spawn(&pid, open_path.c_str(), nullptr, nullptr, argv, environ) != 0)
        return false;

    int status = 0;
    while (waitpid(pid, &status, 0) < 0 && errno == EINTR)
    {
    }
    return WIFEXITED(status) && WEXITSTATUS(status) == 0;
}

#else

const char *InstalledGitCommit()
{
    return CompiledGitCommit();
}

const char *InstalledGitBase()
{
    return CompiledGitBase();
}

std::string CheckStatus(bool)
{
    return "error";
}

bool LaunchUpdater()
{
    return false;
}

#endif

} // namespace storm::game_updater
