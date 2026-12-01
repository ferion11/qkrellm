// SPDX-License-Identifier: GPL-3.0-or-later
#include "pluginhost/pluginloader.h"

#include "core/config.h"

#include <QCoreApplication>
#include <QStandardPaths>
#include <QString>

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <string_view>

#include <dlfcn.h>
#include <sys/stat.h>

namespace qk::pluginhost {

namespace {

/// Accepted until the M4 freeze: exactly the version this host was built with.
constexpr std::uint32_t kMajor = QK_ABI_VERSION_MAJOR;
constexpr std::uint32_t kMinor = QK_ABI_VERSION_MINOR;

/// <dir>/<name>.so
std::string libraryPath(const std::string& dir, const std::string& name)
{
    std::string path = dir;
    path.append(1, '/').append(name).append(".so");
    return path;
}

bool isFile(const std::string& path)
{
    struct stat st{};
    return ::stat(path.c_str(), &st) == 0 && S_ISREG(st.st_mode);
}

/// Why `d` is unusable, or nullptr.
const char* descriptorProblem(const qk_plugin_descriptor* d)
{
    if (d == nullptr) {
        return "qk_plugin_entry() returned no descriptor";
    }
    if (d->abi_major != kMajor || d->abi_minor != kMinor) {
        return "built for another plugin ABI version";
    }
    if (d->struct_size < sizeof(qk_plugin_descriptor)) {
        return "descriptor too small";
    }
    if (d->id == nullptr || d->name == nullptr || d->version == nullptr) {
        return "descriptor without id, name or version";
    }
    if (d->create == nullptr || d->sample == nullptr || d->destroy == nullptr) {
        return "descriptor without create, sample or destroy";
    }
    if (d->flags != 0 || d->reserved0 != 0 || d->reserved1 != 0) {
        return "unknown descriptor flags or reserved0 set";
    }
    if (d->option_count > 0 && d->options == nullptr) {
        return "option_count without options";
    }
    return nullptr;
}

} // namespace

struct PluginLoader::Library
{
    void* handle = nullptr;
    Loaded loaded;

    Library() = default;
    ~Library()
    {
        if (handle != nullptr) {
            ::dlclose(handle);
        }
    }
    Library(const Library&) = delete;
    Library& operator=(const Library&) = delete;
    Library(Library&&) = delete;
    Library& operator=(Library&&) = delete;
};

PluginLoader::PluginLoader() = default;
PluginLoader::~PluginLoader() = default;

std::vector<std::string> PluginLoader::searchPath()
{
    std::vector<std::string> dirs;
    // NOLINTNEXTLINE(concurrency-mt-unsafe): read on the main thread at setup
    if (const char* env = std::getenv("QKRELLM_PLUGIN_PATH"); env != nullptr) {
        std::string_view rest(env);
        while (!rest.empty()) {
            const auto colon = rest.find(':');
            if (const auto dir = rest.substr(0, colon); !dir.empty()) {
                dirs.emplace_back(dir);
            }
            rest = colon == std::string_view::npos ? std::string_view() : rest.substr(colon + 1);
        }
    }
    dirs.push_back((QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) +
                    QStringLiteral("/qkrellm/plugins"))
                       .toStdString());
    if (QCoreApplication::instance() != nullptr) {
        dirs.push_back((QCoreApplication::applicationDirPath() +
                        QStringLiteral("/" QK_PLUGIN_LIBDIR "/qkrellm/plugins"))
                           .toStdString());
    }
    return dirs;
}

std::shared_ptr<const PluginLoader::Loaded> PluginLoader::load(const std::string& name)
{
    ++m_lookups;
    for (const auto& lib : m_libraries) {
        if (lib->loaded.name == name) {
            return {lib, &lib->loaded};
        }
    }
    if (std::ranges::find(m_failed, name) != m_failed.end()) {
        return nullptr;
    }
    const auto failure = [&](const std::string& why) -> std::shared_ptr<const Loaded> {
        qWarning("qkrellm: plugin '%s': %s", name.c_str(), why.c_str());
        m_failed.push_back(name);
        return nullptr;
    };

    if (!core::isValidPluginName(name)) {
        return failure("invalid plugin name (expected [a-z0-9-]+)");
    }
    std::string dir;
    for (const std::string& d : searchPath()) {
        if (isFile(libraryPath(d, name))) {
            dir = d;
            break;
        }
    }
    if (dir.empty()) {
        std::string searched;
        for (const std::string& d : searchPath()) {
            searched.append(searched.empty() ? "" : ", ").append(d);
        }
        return failure("not found (searched " + searched + ")");
    }
    const auto lib = std::make_shared<Library>();
    const std::string path = libraryPath(dir, name);
    lib->handle = ::dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
    if (lib->handle == nullptr) {
        const char* error = ::dlerror(); // NOLINT(concurrency-mt-unsafe): main thread
        return failure(std::string("cannot load: ") + (error != nullptr ? error : path));
    }
    const void* symbol = ::dlsym(lib->handle, QK_PLUGIN_ENTRY_NAME);
    if (symbol == nullptr) {
        return failure(path + " does not export " QK_PLUGIN_ENTRY_NAME);
    }
    qk_plugin_entry_fn entry = nullptr;
    std::memcpy(static_cast<void*>(&entry), static_cast<const void*>(&symbol), sizeof entry);
    const qk_plugin_descriptor* descriptor = entry();
    if (const char* problem = descriptorProblem(descriptor); problem != nullptr) {
        return failure(problem);
    }
    std::string absolute = dir;
    if (char* real = ::realpath(dir.c_str(), nullptr); real != nullptr) {
        absolute = real;
        std::free(real); // NOLINT(cppcoreguidelines-no-malloc): realpath allocates with malloc
    }
    lib->loaded = {.name = name, .dir = std::move(absolute), .descriptor = descriptor};
    m_libraries.push_back(lib);
    return {lib, &lib->loaded};
}

} // namespace qk::pluginhost
