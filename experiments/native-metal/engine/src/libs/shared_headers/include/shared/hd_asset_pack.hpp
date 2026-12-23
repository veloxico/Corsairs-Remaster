#pragma once

#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <string_view>
#include <system_error>
#include <unordered_map>

namespace storm
{
// Optional replacements for game resources. They live in the player's profile,
// not in the signed bundle: removing the folder restores the originals.
class HdAssetPack
{
  public:
    // resourceRoot is lower-case with '/' separators, e.g. "resource/textures/".
    HdAssetPack(std::string_view resourceRoot, const char *environment, const char *folder) : resourceRoot(resourceRoot)
    {
        const char *configured = std::getenv(environment);
        const std::filesystem::path root = configured ? configured : folder;
        std::error_code ec;
        if (root.empty() || !std::filesystem::is_directory(root, ec))
            return;
        for (std::filesystem::recursive_directory_iterator it(root, ec), end; !ec && it != end; it.increment(ec))
        {
            std::error_code fileError;
            if (it->is_regular_file(fileError) && !fileError)
                files.emplace(Key(it->path().lexically_relative(root).string()), it->path());
        }
    }

    const std::filesystem::path *Find(const char *path) const
    {
        if (!path || files.empty())
            return nullptr;
        const auto it = files.find(Key(path));
        return it == files.end() ? nullptr : &it->second;
    }

  private:
    std::string Key(std::string_view path) const
    {
        std::string key;
        key.reserve(path.size());
        for (const char c : path)
        {
            const char out = c == '\\' ? '/' : static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            if (out == '/' && !key.empty() && key.back() == '/')
                continue;
            key.push_back(out);
        }
        if (key.starts_with(resourceRoot))
            key.erase(0, resourceRoot.size());
        return key;
    }

    std::string resourceRoot;
    std::unordered_map<std::string, std::filesystem::path> files;
};
} // namespace storm
