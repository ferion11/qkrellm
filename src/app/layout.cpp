// SPDX-License-Identifier: GPL-3.0-or-later
#include "app/layout.h"

#include "core/clockformat.h"
#include "core/metricregistry.h"
#include "core/monitors/batterymonitor.h"
#include "core/monitors/cpumonitor.h"
#include "core/monitors/diskmonitor.h"
#include "core/monitors/filesystemmonitor.h"
#include "core/monitors/hwmonmonitor.h"
#include "core/monitors/memorymonitor.h"
#include "core/monitors/netmonitor.h"
#include "core/monitors/systemmonitor.h"
#include "core/monitors/wifimonitor.h"
#include "core/sampler.h"
#include "pluginhost/plugininstances.h"
#include "pluginhost/pluginmonitor.h"
#include "ui/mainwindow.h"
#include "ui/textformat.h"

#include <QSysInfo>

#include <algorithm>
#include <array>
#include <ctime>
#include <memory>
#include <optional>

namespace qk::app {

namespace {

constexpr double kTemperatureChartMax = 100.0; // °C at full chart height

using core::MetricHandle;
using core::MetricRegistry;
using core::PanelKind;

std::optional<float> latestOf(const MetricRegistry& registry, MetricHandle h)
{
    const auto& history = registry.history(h);
    return history.empty() ? std::nullopt : std::optional(history.latest());
}

std::tm localNow()
{
    const std::time_t now = std::time(nullptr);
    std::tm local{};
    ::localtime_r(&now, &local);
    return local;
}

/// Builds panels kind by kind; monitors are created on first use and handed to the sampler
/// at the end, in a fixed order.
class Builder
{
public:
    Builder(const core::Config& config, MetricRegistry& registry, ui::MainWindow& window)
        : m_config(&config)
        , m_registry(&registry)
        , m_window(&window)
        , m_theme(&window.theme())
    {}

    /// Number of panels added for `kind`, with that kind's options.
    std::size_t build(PanelKind kind, const core::PanelConfig& options);
    void handOver(core::Sampler& sampler);

private:
    /// The kind's own label from the configuration, or `fallback`.
    [[nodiscard]] QString sectionLabel(QString fallback) const
    {
        return m_options->label.empty() ? std::move(fallback)
                                        : QString::fromStdString(m_options->label);
    }
    /// The label configured for device `k` of the kind's list, or `fallback`.
    [[nodiscard]] QString deviceLabel(std::size_t k, QString fallback) const
    {
        const std::string_view label = m_options->deviceLabel(k);
        return label.empty()
                   ? std::move(fallback)
                   : QString::fromUtf8(label.data(), static_cast<qsizetype>(label.size()));
    }

    /// Adds a panel, applying the options every kind shares: chart on/off and height, and
    /// "used/total" (defaults leave the spec as built).
    void add(ui::PanelSpec spec)
    {
        if (!m_options->chart) {
            spec.series.clear();
        }
        spec.chartHeight = m_options->chartHeight.value_or(0);
        if (!m_options->showTotal) {
            spec.totalMetric.reset();
        }
        m_window->addPanel(std::move(spec));
        ++m_added;
    }

    core::CpuMonitor& cpu();
    core::MemoryMonitor& mem();
    core::DiskMonitor& disk();
    core::FilesystemMonitor& filesystems();
    core::NetMonitor& net();
    core::HwmonMonitor& hwmon();
    core::BatteryMonitor& battery();
    core::SystemMonitor& system();
    core::WifiMonitor& wifi();

    void addHost();
    void addClock();
    void addCpu();
    void addMem();
    void addSwap();
    void addDisk();
    void addFilesystems();
    void addNet();
    void addSensors();
    void addBattery();
    void addLoad();
    void addUptime();
    void addWifi();

    const core::Config* m_config;
    MetricRegistry* m_registry;
    ui::MainWindow* m_window;
    const ui::Theme* m_theme;
    std::size_t m_added = 0;
    const core::PanelConfig* m_options = nullptr; ///< options of the kind being built
    std::unique_ptr<core::CpuMonitor> m_cpu;
    std::unique_ptr<core::MemoryMonitor> m_mem;
    std::unique_ptr<core::DiskMonitor> m_disk;
    std::unique_ptr<core::FilesystemMonitor> m_filesystems;
    std::unique_ptr<core::NetMonitor> m_net;
    std::unique_ptr<core::HwmonMonitor> m_hwmon;
    std::unique_ptr<core::BatteryMonitor> m_battery;
    std::unique_ptr<core::SystemMonitor> m_system;
    std::unique_ptr<core::WifiMonitor> m_wifi;
};

core::CpuMonitor& Builder::cpu()
{
    if (!m_cpu) {
        m_cpu = std::make_unique<core::CpuMonitor>(*m_registry, "/proc/stat",
                                                   m_config->panel(core::PanelKind::Cpu).perCpu);
        if (!m_cpu->isValid()) {
            qWarning("qkrellm: cannot read /proc/stat; CPU monitor disabled");
        }
    }
    return *m_cpu;
}

core::MemoryMonitor& Builder::mem()
{
    if (!m_mem) {
        m_mem = std::make_unique<core::MemoryMonitor>(*m_registry);
        if (!m_mem->isValid()) {
            qWarning("qkrellm: cannot read /proc/meminfo; memory monitor disabled");
        }
    }
    return *m_mem;
}

core::DiskMonitor& Builder::disk()
{
    if (!m_disk) {
        m_disk = std::make_unique<core::DiskMonitor>(*m_registry);
    }
    return *m_disk;
}

core::FilesystemMonitor& Builder::filesystems()
{
    if (!m_filesystems) {
        m_filesystems = std::make_unique<core::FilesystemMonitor>(*m_registry, m_options->devices);
    }
    return *m_filesystems;
}

core::NetMonitor& Builder::net()
{
    if (!m_net) {
        m_net = std::make_unique<core::NetMonitor>(*m_registry, m_options->devices);
        if (!m_net->isValid()) {
            qWarning("qkrellm: cannot read /proc/net/dev; network monitor disabled");
        }
    }
    return *m_net;
}

core::HwmonMonitor& Builder::hwmon()
{
    if (!m_hwmon) {
        m_hwmon = std::make_unique<core::HwmonMonitor>(*m_registry);
    }
    return *m_hwmon;
}

core::BatteryMonitor& Builder::battery()
{
    if (!m_battery) {
        m_battery = std::make_unique<core::BatteryMonitor>(*m_registry);
    }
    return *m_battery;
}

core::SystemMonitor& Builder::system()
{
    if (!m_system) {
        m_system = std::make_unique<core::SystemMonitor>(*m_registry);
    }
    return *m_system;
}

core::WifiMonitor& Builder::wifi()
{
    if (!m_wifi) {
        m_wifi = std::make_unique<core::WifiMonitor>(*m_registry, m_options->devices);
        if (!m_wifi->isValid()) {
            qWarning("qkrellm: cannot read /proc/net/wireless; WiFi shows \"--\"");
        }
    }
    return *m_wifi;
}

std::size_t Builder::build(PanelKind kind, const core::PanelConfig& options)
{
    m_options = &options;
    const std::size_t before = m_added;
    switch (kind) {
    case PanelKind::Host:
        addHost();
        break;
    case PanelKind::Clock:
        addClock();
        break;
    case PanelKind::Cpu:
        addCpu();
        break;
    case PanelKind::Load:
        addLoad();
        break;
    case PanelKind::Mem:
        addMem();
        break;
    case PanelKind::Swap:
        addSwap();
        break;
    case PanelKind::Disk:
        addDisk();
        break;
    case PanelKind::Fs:
        addFilesystems();
        break;
    case PanelKind::Net:
        addNet();
        break;
    case PanelKind::Wifi:
        addWifi();
        break;
    case PanelKind::Sensors:
        addSensors();
        break;
    case PanelKind::Battery:
        addBattery();
        break;
    case PanelKind::Uptime:
        addUptime();
        break;
    }
    return m_added - before;
}

void Builder::handOver(core::Sampler& sampler)
{
    // Same order as before configuration existed (sampling order is otherwise irrelevant).
    if (m_cpu) {
        sampler.addMonitor(std::move(m_cpu));
    }
    if (m_mem) {
        sampler.addMonitor(std::move(m_mem));
    }
    if (m_disk) {
        sampler.addMonitor(std::move(m_disk));
    }
    if (m_filesystems) {
        sampler.addMonitor(std::move(m_filesystems));
    }
    if (m_net) {
        sampler.addMonitor(std::move(m_net));
    }
    if (m_hwmon) {
        sampler.addMonitor(std::move(m_hwmon));
    }
    if (m_battery && m_battery->hasBattery()) { // adapters alone are not shown
        sampler.addMonitor(std::move(m_battery));
    }
    if (m_system) {
        sampler.addMonitor(std::move(m_system));
    }
    if (m_wifi) {
        sampler.addMonitor(std::move(m_wifi));
    }
}

/// The machine's host name (or the user's label), like GKrellM's top row.
void Builder::addHost()
{
    add({.label = sectionLabel(QSysInfo::machineHostName())});
}

/// Date (label) and time (value) in the configured formats; "11-23 14:45" by default.
void Builder::addClock()
{
    // Parsed once here (setup); formatting each tick writes into the panel's buffer.
    const auto render = [](std::shared_ptr<const core::ClockFormat> format) {
        return [format = std::move(format)](ui::TextBuffer& buffer) {
            const std::tm t = localNow();
            const std::size_t n = format->format(t, buffer);
            return QStringView(buffer.data(), static_cast<qsizetype>(n));
        };
    };
    add({
        .labelText = render(std::make_shared<const core::ClockFormat>(
            QString::fromStdString(m_config->dateFormat))),
        .valueText = render(std::make_shared<const core::ClockFormat>(
            QString::fromStdString(m_config->timeFormat))),
    });
}

/// The all-CPU chart and/or one chart per logical CPU ("CPU0", ...), system under user.
void Builder::addCpu()
{
    const core::CpuMonitor& c = cpu();
    if (m_options->aggregate) {
        add({
            .label = sectionLabel(QStringLiteral("CPU")),
            .valueMetric = c.busy(),
            .series =
                {
                    {.metric = c.system(), .color = m_theme->seriesSecondary},
                    {.metric = c.user(), .color = m_theme->seriesPrimary},
                },
        });
    }
    if (!m_options->perCpu) {
        return;
    }
    for (std::size_t i = 0; i < c.cpuCount(); ++i) {
        add({
            .label = QString::fromStdString(m_registry->info(c.cpuBusy(i)).label),
            .valueMetric = c.cpuBusy(i),
            .series =
                {
                    {.metric = c.cpuSystem(i), .color = m_theme->seriesSecondary},
                    {.metric = c.cpuUser(i), .color = m_theme->seriesPrimary},
                },
        });
    }
}

void Builder::addLoad()
{
    const core::SystemMonitor& s = system();
    if (!s.hasLoad()) {
        return;
    }
    add({
        .label = sectionLabel(QStringLiteral("Load")),
        .valueText =
            [reg = m_registry, load = s.load1()](ui::TextBuffer& buffer) {
                return ui::formatLoad(buffer, latestOf(*reg, load));
            },
    });
}

void Builder::addMem()
{
    const core::MemoryMonitor& m = mem();
    add({
        .label = sectionLabel(QStringLiteral("Mem")),
        .valueMetric = m.usedBytes(),
        .valueFormat = ui::ValueFormat::Bytes,
        .totalMetric = m.totalBytes(),
        .series =
            {
                {.metric = m.used(), .color = m_theme->seriesPrimary},
                {.metric = m.cache(), .color = m_theme->seriesMuted},
            },
    });
}

void Builder::addSwap()
{
    const core::MemoryMonitor& m = mem();
    if (!m.hasSwap()) {
        return;
    }
    add({
        .label = sectionLabel(QStringLiteral("Swap")),
        .valueMetric = m.swapUsedBytes(),
        .valueFormat = ui::ValueFormat::Bytes,
        .totalMetric = m.swapTotalBytes(),
        .series = {{.metric = m.swapUsed(), .color = m_theme->seriesSecondary}},
    });
}

void Builder::addDisk()
{
    const core::DiskMonitor& d = disk();
    if (d.disks().empty()) {
        return;
    }
    add({
        .label = sectionLabel(QStringLiteral("Disk")),
        .valueMetric = d.total(),
        .valueFormat = ui::ValueFormat::Bytes,
        .series =
            {
                {.metric = d.read(), .color = m_theme->seriesPrimary},
                {.metric = d.write(), .color = m_theme->seriesSecondary},
            },
        .chartScale = ui::ChartScale::Auto,
    });
}

void Builder::addFilesystems()
{
    const auto& mounts = filesystems().mounts();
    for (std::size_t k = 0; k < mounts.size(); ++k) {
        const auto& fs = mounts[k];
        const QString label = deviceLabel(k, QString::fromStdString(fs.mountPoint));
        if (m_options->showBytes) { // "/tmp 1.2G / 60G", like the memory row
            add({
                .label = label,
                .valueMetric = fs.usedBytes,
                .valueFormat = ui::ValueFormat::Bytes,
                .totalMetric = fs.totalBytes,
            });
        } else { // "/home 25%"
            add({.label = label, .valueMetric = fs.used});
        }
    }
}

void Builder::addNet()
{
    const auto& interfaces = net().interfaces();
    for (std::size_t k = 0; k < interfaces.size(); ++k) {
        const auto& itf = interfaces[k];
        add({
            .label = deviceLabel(k, QString::fromStdString(itf.name)),
            .valueMetric = itf.total,
            .valueFormat = ui::ValueFormat::Bytes,
            .series =
                {
                    {.metric = itf.rx, .color = m_theme->seriesPrimary},
                    {.metric = itf.tx, .color = m_theme->seriesSecondary},
                },
            .chartScale = ui::ChartScale::Auto,
        });
    }
}

/// The CPU temperature as a chart panel ("Temp"), the other sensors as header-only rows.
/// Configured ids (qkrellm.conf [sensors] show) in their order, else the default selection;
/// an id that is not present shows "--" under its chip name until it appears.
void Builder::addSensors()
{
    using sensors::HwmonSensor;
    core::HwmonMonitor& h = hwmon();
    std::vector<std::optional<std::size_t>> shown; // index, or nullopt for a missing id
    if (m_options->devices.empty()) {
        for (const std::size_t i : h.defaultSelection()) {
            shown.emplace_back(i);
        }
    } else {
        for (const std::string& id : m_options->devices) {
            shown.push_back(h.indexOfId(id));
        }
    }
    // Several shown temperatures of one chip: label each by its own name ("Core 1").
    const auto sharesChip = [&](std::size_t i) {
        const HwmonSensor& s = h.sensors()[i];
        return std::ranges::count_if(shown, [&](const std::optional<std::size_t>& o) {
                   if (!o) {
                       return false;
                   }
                   const HwmonSensor& t = h.sensors()[*o];
                   return t.kind == HwmonSensor::Kind::Temperature && t.hwmon == s.hwmon;
               }) > 1;
    };
    const auto cpuTemp = h.cpuTemperature();
    const ui::ValueFormat fanFormat =
        m_options->fanUnit ? ui::ValueFormat::Rpm : ui::ValueFormat::Number;
    for (std::size_t k = 0; k < shown.size(); ++k) {
        if (!shown[k]) { // configured but missing: registered under its id, read later
            const std::string& id = m_options->devices.at(k);
            const auto handle = h.enableId(id);
            if (!handle) {
                qWarning("qkrellm: config: sensors/show: malformed sensor id '%s'", id.c_str());
                continue;
            }
            std::string present;
            for (std::size_t i = 0; i < h.sensors().size(); ++i) {
                present += (i == 0 ? "" : ", ") + h.sensorId(i);
            }
            qWarning("qkrellm: config: sensors/show: '%s' not present; looking for it every "
                     "%d s (present: %s)",
                     id.c_str(), core::HwmonMonitor::kRetryTicks, present.c_str());
            const bool temp = id.substr(id.rfind('.') + 1).starts_with("temp");
            add({
                .label = deviceLabel(k, QString::fromStdString(id.substr(0, id.find('.')))),
                .valueMetric = handle,
                .valueFormat = temp ? ui::ValueFormat::Celsius : fanFormat,
            });
            continue;
        }
        const std::size_t i = shown[k].value_or(0); // present: the branch above handled nullopt
        const auto handle = h.enable(i);
        if (!handle) {
            continue;
        }
        const HwmonSensor& s = h.sensors()[i];
        const bool temp = s.kind == HwmonSensor::Kind::Temperature;
        ui::PanelSpec spec{
            .label = deviceLabel(k, QString::fromStdString(h.rowLabel(i, temp && sharesChip(i)))),
            .valueMetric = handle,
            .valueFormat = temp ? ui::ValueFormat::Celsius : fanFormat,
        };
        if (cpuTemp && i == *cpuTemp) {
            spec.label = deviceLabel(k, QStringLiteral("Temp"));
            spec.series = {{.metric = *handle, .color = m_theme->seriesSecondary}};
            spec.chartMaximum = kTemperatureChartMax;
        }
        add(std::move(spec));
    }
}

/// "Bat 65% 1:23" while on battery; the label turns into "AC" when an adapter is online.
void Builder::addBattery()
{
    const core::BatteryMonitor& b = battery();
    if (!b.hasBattery()) {
        return;
    }
    const MetricRegistry* reg = m_registry;
    add({
        .labelText = [reg, ac = b.ac()](ui::TextBuffer&) -> QStringView {
            return latestOf(*reg, ac).value_or(0.0F) > 0.5F ? u"AC" : u"Bat";
        },
        .valueText =
            [reg, charge = b.charge(), seconds = b.seconds()](ui::TextBuffer& buffer) {
                const auto s = latestOf(*reg, seconds);
                return ui::formatBattery(buffer, latestOf(*reg, charge),
                                         s ? std::optional<double>(*s) : std::nullopt);
            },
    });
}

/// "wlan0 54%" (or "-73dBm"): one header-only row per configured interface, or one automatic row
/// named after the interface listed at startup ("WiFi" if none yet).
void Builder::addWifi()
{
    const auto& rows = wifi().rows();
    for (std::size_t k = 0; k < rows.size(); ++k) {
        const std::string& name = rows[k].name;
        add({
            .label = deviceLabel(k, name.empty() ? QStringLiteral("WiFi")
                                                 : QString::fromStdString(name)),
            .valueMetric = rows[k].level,
            .valueFormat =
                m_options->percent ? ui::ValueFormat::SignalPercent : ui::ValueFormat::Dbm,
        });
    }
}

void Builder::addUptime()
{
    add({
        .label = sectionLabel(QStringLiteral("Up")),
        .valueText =
            [reg = m_registry, uptime = system().uptime()](ui::TextBuffer& buffer) {
                return ui::formatUptime(buffer, latestOf(*reg, uptime));
            },
    });
}

ui::ValueFormat valueFormatOf(std::uint32_t format)
{
    switch (format) {
    case QK_FORMAT_PERCENT:
        return ui::ValueFormat::Percent;
    case QK_FORMAT_CELSIUS:
        return ui::ValueFormat::Celsius;
    case QK_FORMAT_RPM:
        return ui::ValueFormat::Rpm;
    case QK_FORMAT_BYTES:
    case QK_FORMAT_BYTES_PER_SECOND:
        return ui::ValueFormat::Bytes;
    case QK_FORMAT_HERTZ:
        return ui::ValueFormat::Hertz;
    case QK_FORMAT_MILLISECONDS:
        return ui::ValueFormat::Milliseconds;
    case QK_FORMAT_DBM:
        return ui::ValueFormat::Dbm;
    default:
        return ui::ValueFormat::Number;
    }
}

/// `text` copied into `buffer` (no allocation; cut to the buffer).
QStringView copyText(ui::TextBuffer& buffer, std::u16string_view text)
{
    const std::size_t n = std::min(text.size(), buffer.size());
    std::copy_n(text.begin(), n, buffer.begin());
    return {buffer.data(), static_cast<qsizetype>(n)};
}

/// A plugin row's picture as the panel takes it (a view, valid until the next publish).
ui::PanelImage panelImageOf(const pluginhost::PluginImage& image)
{
    auto kind = ui::PanelImage::Kind::None;
    switch (image.kind) {
    case pluginhost::PluginImage::Kind::Png:
        kind = ui::PanelImage::Kind::Png;
        break;
    case pluginhost::PluginImage::Kind::Rgba:
        kind = ui::PanelImage::Kind::Rgba;
        break;
    case pluginhost::PluginImage::Kind::None:
        break;
    }
    return {
        .kind = kind,
        .width = static_cast<int>(image.width),
        .height = static_cast<int>(image.height),
        .bytes = std::span(image.bytes),
        .generation = image.generation,
    };
}

/// A plugin row's chart: fixed at chart_max when given; otherwise fractions are 0..1, bytes
/// use the byte scale (ADR 0012) and everything else a 1-2-5 scale labelled in its format.
void setPluginChart(ui::PanelSpec& spec, std::uint32_t format, double chartMax)
{
    if (chartMax > 0.0) {
        spec.chartScale = ui::ChartScale::Fixed;
        spec.chartMaximum = chartMax;
        return;
    }
    switch (format) {
    case QK_FORMAT_PERCENT:
        spec.chartScale = ui::ChartScale::Fixed;
        spec.chartMaximum = 1.0;
        return;
    case QK_FORMAT_BYTES:
    case QK_FORMAT_BYTES_PER_SECOND:
        spec.chartScale = ui::ChartScale::Auto;
        return;
    case QK_FORMAT_CELSIUS:
        spec.chartScaleLabel = &ui::formatCelsius;
        break;
    case QK_FORMAT_RPM:
        spec.chartScaleLabel = &ui::formatRpm;
        break;
    case QK_FORMAT_HERTZ:
        spec.chartScaleLabel = &ui::formatHertz;
        break;
    case QK_FORMAT_MILLISECONDS:
        spec.chartScaleLabel = &ui::formatMilliseconds;
        break;
    case QK_FORMAT_DBM:
        spec.chartScaleLabel = &ui::formatDbm;
        break;
    default:
        spec.chartScaleLabel = &ui::formatNumber;
        break;
    }
    spec.chartScale = ui::ChartScale::AutoDecimal;
}

/// Loads, creates and shows the plugins placed after `after`; their monitors go to
/// `sampler`. Returns the number of panels added.
std::size_t buildPlugins(const core::Config& config, std::optional<PanelKind> after,
                         pluginhost::PluginInstances& plugins, MetricRegistry& registry,
                         core::Sampler& sampler, ui::MainWindow& window, LayoutResult& result)
{
    std::size_t added = 0;
    for (const core::PluginPlacement& placement : config.plugins) {
        if (placement.after != after ||
            std::ranges::find(result.plugins, placement.name) != result.plugins.end()) {
            continue; // elsewhere, or listed twice in a hand-made Config: built once
        }
        const auto settings = config.pluginSettings.find(placement.name);
        auto monitor = plugins.acquire(
            placement.name,
            settings != config.pluginSettings.end() ? settings->second : core::PluginSettings{},
            registry, sampler.interval());
        if (!monitor) {
            continue;
        }
        const std::shared_ptr<const pluginhost::PluginMonitor> shared = monitor;
        for (std::size_t index = 0; index < monitor->rows().size(); ++index) {
            const auto& row = monitor->rows()[index];
            const QString label = QString::fromStdString(row.label);
            if (row.format == QK_FORMAT_IMAGE) {
                window.addPanel({
                    .label = label,
                    .image = [shared, index] { return panelImageOf(shared->image(index)); },
                    .imageSize =
                        QSize(static_cast<int>(row.imageWidth), static_cast<int>(row.imageHeight)),
                });
                ++added;
                continue;
            }
            ui::PanelSpec spec{
                .label = label,
                // The plugin's set_text(): a TEXT row's value, any other row's label.
                .labelText = [shared, index, label](ui::TextBuffer& buffer) -> QStringView {
                    const std::u16string_view text = shared->text(index);
                    return text.empty() ? QStringView(label) : copyText(buffer, text);
                },
                .chartHeight = row.chartHeight,
            };
            if (row.format == QK_FORMAT_TEXT) {
                spec.labelText = nullptr; // the declared label; set_text is the value
                spec.valueText = [shared, index](ui::TextBuffer& buffer) {
                    return copyText(buffer, shared->text(index));
                };
            } else {
                spec.valueMetric = row.metric;
                spec.valueFormat = valueFormatOf(row.format);
            }
            if (row.chart) {
                spec.series = {
                    ui::ChartSeries{
                        .metric = row.metric,
                        .color = window.theme().seriesPrimary,
                    },
                };
                setPluginChart(spec, row.format, row.chartMax);
            }
            window.addPanel(std::move(spec));
            ++added;
        }
        result.plugins.push_back(placement.name);
        sampler.addMonitor(std::move(monitor));
    }
    return added;
}

} // namespace

LayoutResult buildLayout(const core::Config& config, core::MetricRegistry& registry,
                         core::Sampler& sampler, ui::MainWindow& window,
                         pluginhost::PluginInstances* plugins)
{
    Builder builder(config, registry, window);
    LayoutResult result;
    if (plugins != nullptr) {
        plugins->beginBuild();
    }
    const bool withPlugins = plugins != nullptr && !config.plugins.empty();
    if (withPlugins) {
        result.panelCount +=
            buildPlugins(config, std::nullopt, *plugins, registry, sampler, window, result);
    }
    std::array<bool, core::kPanelKindCount> done{};
    for (const PanelKind kind : config.order) {
        // A Config built by hand (the preferences) may repeat a kind: build it once.
        bool& seen = done.at(static_cast<std::size_t>(kind));
        if (seen) {
            continue;
        }
        seen = true;
        if (config.panel(kind).enabled) {
            if (const std::size_t added = builder.build(kind, config.panel(kind)); added > 0) {
                result.built.push_back(kind);
                result.panelCount += added;
            }
        }
        if (withPlugins) { // placed after this kind, shown or not
            result.panelCount +=
                buildPlugins(config, kind, *plugins, registry, sampler, window, result);
        }
    }
    builder.handOver(sampler);
    if (plugins != nullptr) {
        plugins->endBuild(); // the ones no longer enabled (or that failed) go now
    }
    return result;
}

} // namespace qk::app
