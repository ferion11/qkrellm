// SPDX-License-Identifier: GPL-3.0-or-later
#include "pluginhost/pluginloader.h"

#include "core/config.h"
#include "pluginhost/abisizes.h"
#include "pluginhost/pluginoptions.h"

#include <QCoreApplication>
#include <QDir>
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

/// ABI 1.x: this major, any minor (later minors only append to the structs).
constexpr std::uint32_t kMajor = QK_ABI_VERSION_MAJOR;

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
    // Nothing past struct_size is read: abi_major sits at the same offset in every version.
    if (d->struct_size < offsetof(qk_plugin_descriptor, abi_minor)) {
        return "descriptor too small";
    }
    if (d->abi_major != kMajor) {
        return d->abi_major == 0 ? "built for another plugin ABI version (0.x; this qkrellm "
                                   "takes 1.x)"
                                 : "built for another plugin ABI version (a later major; this "
                                   "qkrellm takes 1.x)";
    }
    if (d->struct_size < kDescriptorSizeV1) {
        return "descriptor too small";
    }
    if (d->id == nullptr || d->name == nullptr || d->version == nullptr) {
        return "descriptor without id, name or version";
    }
    if (d->create == nullptr || d->sample == nullptr || d->destroy == nullptr) {
        return "descriptor without create, sample or destroy";
    }
    if ((d->flags & QK_FLAGS_REQUIRED & ~std::uint32_t{QK_PLUGIN_SLOW}) != 0 || d->reserved0 != 0 ||
        d->reserved1 != 0) {
        return "unknown descriptor flags or reserved fields set";
    }
    if ((d->option_count > 0 && d->options == nullptr) || d->option_count > QK_MAX_OPTIONS) {
        return "option_count without options, or above QK_MAX_OPTIONS";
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

std::vector<core::DeviceCatalog::Plugin> PluginLoader::discover()
{
    using Option = core::DeviceCatalog::PluginOption;
    std::vector<core::DeviceCatalog::Plugin> found;
    std::vector<std::string> seen;
    for (const std::string& dir : searchPath()) {
        const QStringList files =
            QDir(QString::fromStdString(dir)).entryList({QStringLiteral("*.so")}, QDir::Files);
        for (const QString& file : files) {
            const std::string name = file.chopped(3).toStdString();
            if (!core::isValidPluginName(name) || std::ranges::find(seen, name) != seen.end()) {
                continue; // not a plugin name, or shadowed by an earlier directory
            }
            seen.push_back(name); // the first file of a name is the one load() takes
            const std::string path = libraryPath(dir, name);
            const std::unique_ptr<void, int (*)(void*)> handle(
                ::dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL), &::dlclose);
            const void* symbol = handle ? ::dlsym(handle.get(), QK_PLUGIN_ENTRY_NAME) : nullptr;
            if (symbol == nullptr) {
                qDebug("qkrellm: plugin discovery: %s skipped (not loadable or no entry)",
                       path.c_str());
                continue;
            }
            qk_plugin_entry_fn entry = nullptr;
            std::memcpy(static_cast<void*>(&entry), static_cast<const void*>(&symbol),
                        sizeof entry);
            const qk_plugin_descriptor* d = entry();
            if (const char* problem = descriptorProblem(d); problem != nullptr) {
                qDebug("qkrellm: plugin discovery: %s skipped (%s)", path.c_str(), problem);
                continue;
            }
            core::DeviceCatalog::Plugin plugin{
                .name = name,
                .title = d->name,
                .description = d->description != nullptr ? d->description : "",
                .options = {},
            };
            const PluginOptions options(name, *d, {}, /*report=*/false);
            for (const PluginOptions::Value& v : options.values()) {
                plugin.options.push_back({
                    .key = v.key,
                    .label = v.label,
                    .type = static_cast<Option::Type>(v.type),
                    .min = v.min,
                    .max = v.max,
                    .defaultValue = v.defaultValue,
                });
            }
            found.push_back(std::move(plugin)); // strings copied: safe after dlclose
        }
    }
    std::ranges::sort(found, {}, &core::DeviceCatalog::Plugin::name);
    return found;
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
    // First match wins, except that a build for another ABI major (a 0.x build left in the
    // user's directory, say) is skipped with a warning naming it: a 1.x build further on
    // the path is used instead.
    std::string dir;
    std::shared_ptr<Library> lib;
    const qk_plugin_descriptor* descriptor = nullptr;
    bool skipped = false;
    for (const std::string& d : searchPath()) {
        const std::string path = libraryPath(d, name);
        if (!isFile(path)) {
            continue;
        }
        auto candidate = std::make_shared<Library>();
        candidate->handle = ::dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
        if (candidate->handle == nullptr) {
            const char* error = ::dlerror(); // NOLINT(concurrency-mt-unsafe): main thread
            return failure(std::string("cannot load: ") + (error != nullptr ? error : path));
        }
        const void* symbol = ::dlsym(candidate->handle, QK_PLUGIN_ENTRY_NAME);
        if (symbol == nullptr) {
            return failure(path + " does not export " QK_PLUGIN_ENTRY_NAME);
        }
        qk_plugin_entry_fn entry = nullptr;
        std::memcpy(static_cast<void*>(&entry), static_cast<const void*>(&symbol), sizeof entry);
        const qk_plugin_descriptor* found = entry();
        if (found != nullptr && found->struct_size >= offsetof(qk_plugin_descriptor, reserved0) &&
            found->abi_major != kMajor) {
            qWarning("qkrellm: plugin '%s': %s is built for plugin ABI %u.%u; this qkrellm "
                     "takes %u.x: rebuild or remove it",
                     name.c_str(), path.c_str(), found->abi_major, found->abi_minor, kMajor);
            skipped = true;
            continue; // the candidate is unloaded here
        }
        dir = d;
        lib = std::move(candidate);
        descriptor = found;
        break;
    }
    if (lib == nullptr) {
        if (skipped) { // already explained
            m_failed.push_back(name);
            return nullptr;
        }
        std::string searched;
        for (const std::string& d : searchPath()) {
            searched.append(searched.empty() ? "" : ", ").append(d);
        }
        return failure("not found (searched " + searched + ")");
    }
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
