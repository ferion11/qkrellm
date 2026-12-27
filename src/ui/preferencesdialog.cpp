// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/preferencesdialog.h"

#include "core/clockformat.h"
#include "ui/themeloader.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFontComboBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QSpinBox>
#include <QStackedWidget>
#include <QSysInfo>
#include <QTableWidget>
#include <QVBoxLayout>

#include <algorithm>
#include <climits>
#include <ctime>
#include <optional>
#include <utility>

namespace qk::ui {

namespace {

/// Order-list items of plugins carry their name in this role (built-in kinds: empty).
constexpr int kPluginRole = Qt::UserRole + 1;
/// Set on a plugin page widget once the user changed it.
constexpr const char* kEditedProperty = "qkEdited";

using core::PanelKind;

constexpr int kNameColumn = 1;

/// A label as stored: trimmed, without commas (they separate items in qkrellm.conf lists).
std::string labelText(const QString& text)
{
    return QString(text).remove(u',').simplified().toStdString();
}
constexpr int kLabelColumn = 2;

QString kindTitle(PanelKind kind)
{
    switch (kind) {
    case PanelKind::Host:
        return PreferencesDialog::tr("Host name");
    case PanelKind::Clock:
        return PreferencesDialog::tr("Clock");
    case PanelKind::Cpu:
        return PreferencesDialog::tr("CPU");
    case PanelKind::Load:
        return PreferencesDialog::tr("Load");
    case PanelKind::Mem:
        return PreferencesDialog::tr("Memory");
    case PanelKind::Swap:
        return PreferencesDialog::tr("Swap");
    case PanelKind::Disk:
        return PreferencesDialog::tr("Disk");
    case PanelKind::Fs:
        return PreferencesDialog::tr("Filesystems");
    case PanelKind::Net:
        return PreferencesDialog::tr("Network");
    case PanelKind::Wifi:
        return PreferencesDialog::tr("WiFi");
    case PanelKind::Sensors:
        return PreferencesDialog::tr("Sensors");
    case PanelKind::Battery:
        return PreferencesDialog::tr("Battery");
    case PanelKind::Uptime:
        return PreferencesDialog::tr("Uptime");
    }
    return {};
}

/// The label a panel shows when the user sets none (layout.cpp's defaults).
QString defaultLabel(PanelKind kind)
{
    switch (kind) {
    case PanelKind::Host:
        return QSysInfo::machineHostName();
    case PanelKind::Cpu:
        return QStringLiteral("CPU");
    case PanelKind::Load:
        return QStringLiteral("Load");
    case PanelKind::Mem:
        return QStringLiteral("Mem");
    case PanelKind::Swap:
        return QStringLiteral("Swap");
    case PanelKind::Disk:
        return QStringLiteral("Disk");
    case PanelKind::Uptime:
        return QStringLiteral("Up");
    default:
        return {};
    }
}

QString optionName(PanelKind kind, const char* option)
{
    const std::string_view key = core::panelKindKey(kind);
    return QString::fromLatin1(key.data(), static_cast<qsizetype>(key.size())) + u'.' +
           QString::fromLatin1(option);
}

QCheckBox* addCheck(QFormLayout* form, PanelKind kind, const char* option, const QString& text,
                    bool checked)
{
    auto* box = new QCheckBox(text);
    box->setObjectName(optionName(kind, option));
    box->setChecked(checked);
    form->addRow(box);
    return box;
}

/// Moves the current row of `table` by `delta` (-1 up, +1 down), keeping it current.
void moveRow(QTableWidget* table, int delta)
{
    const int row = table->currentRow();
    const int target = row + delta;
    if (row < 0 || target < 0 || target >= table->rowCount()) {
        return;
    }
    for (int column = 0; column < table->columnCount(); ++column) {
        QTableWidgetItem* a = table->takeItem(row, column);
        QTableWidgetItem* b = table->takeItem(target, column);
        table->setItem(row, column, b);
        table->setItem(target, column, a);
    }
    table->setCurrentCell(target, table->currentColumn());
}

} // namespace

PreferencesDialog::PreferencesDialog(core::Config config, core::DeviceCatalog catalog,
                                     QWidget* parent)
    : QDialog(parent)
    , m_original(std::move(config))
    , m_catalog(std::move(catalog))
{
    setWindowTitle(tr("qkrellm preferences"));

    auto* pages = new QListWidget;
    pages->setObjectName(QStringLiteral("pages"));
    auto* stack = new QStackedWidget;
    pages->addItem(tr("General"));
    stack->addWidget(generalPage());
    for (const PanelKind kind : {
             PanelKind::Host,
             PanelKind::Cpu,
             PanelKind::Load,
             PanelKind::Mem,
             PanelKind::Swap,
             PanelKind::Disk,
             PanelKind::Fs,
             PanelKind::Net,
             PanelKind::Wifi,
             PanelKind::Sensors,
             PanelKind::Uptime,
         }) {
        pages->addItem(kindTitle(kind));
        stack->addWidget(kindPage(kind));
    }
    for (const std::string& name : pluginNames()) {
        const auto* info = pluginInfo(name);
        pages->addItem(info != nullptr ? QString::fromStdString(info->title)
                                       : QString::fromStdString(name));
        stack->addWidget(pluginPage(name));
    }
    pages->setFixedWidth(pages->sizeHintForColumn(0) + (4 * pages->frameWidth()) + 8);
    connect(pages, &QListWidget::currentRowChanged, stack, &QStackedWidget::setCurrentIndex);
    pages->setCurrentRow(0);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Apply |
                                         QDialogButtonBox::Cancel);
    buttons->setObjectName(QStringLiteral("buttons"));
    connect(buttons->button(QDialogButtonBox::Apply), &QPushButton::clicked, this,
            [this] { emit applyRequested(this->config()); });
    connect(buttons, &QDialogButtonBox::accepted, this,
            [this] { emit acceptRequested(this->config()); });
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    auto* body = new QHBoxLayout;
    body->addWidget(pages);
    body->addWidget(stack, 1);
    auto* layout = new QVBoxLayout(this);
    layout->addLayout(body);
    layout->addWidget(buttons);
}

QWidget* PreferencesDialog::generalPage()
{
    auto* page = new QWidget;
    auto* layout = new QVBoxLayout(page);
    layout->addWidget(new QLabel(tr("Panels, top to bottom (unchecked: hidden):")));

    m_order = new QListWidget;
    m_order->setObjectName(QStringLiteral("order"));
    const auto addPlugin = [this](const std::string& name, bool enabled) {
        const auto* info = pluginInfo(name);
        auto* item = new QListWidgetItem(
            info != nullptr ? QString::fromStdString(info->title)
                            : tr("%1 (not found)").arg(QString::fromStdString(name)),
            m_order);
        item->setData(kPluginRole, QString::fromStdString(name));
        item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
        item->setCheckState(enabled ? Qt::Checked : Qt::Unchecked);
    };
    const auto addPluginsAfter = [&](std::optional<PanelKind> after) {
        for (const core::PluginPlacement& p : m_original.plugins) {
            if (p.after == after) {
                addPlugin(p.name, true);
            }
        }
    };
    addPluginsAfter(std::nullopt);
    for (const PanelKind kind : m_original.order) {
        auto* item = new QListWidgetItem(kindTitle(kind), m_order);
        item->setData(Qt::UserRole, static_cast<int>(kind));
        item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
        item->setCheckState(m_original.panel(kind).enabled ? Qt::Checked : Qt::Unchecked);
        addPluginsAfter(kind);
    }
    for (const auto& plugin : m_catalog.plugins) { // installed, not enabled: at the end
        if (std::ranges::none_of(m_original.plugins,
                                 [&](const auto& p) { return p.name == plugin.name; })) {
            addPlugin(plugin.name, false);
        }
    }
    auto* up = new QPushButton(tr("Up"));
    up->setObjectName(QStringLiteral("orderUp"));
    auto* down = new QPushButton(tr("Down"));
    down->setObjectName(QStringLiteral("orderDown"));
    const auto move = [this](int delta) {
        const int row = m_order->currentRow();
        const int target = row + delta;
        if (row < 0 || target < 0 || target >= m_order->count()) {
            return;
        }
        QListWidgetItem* item = m_order->takeItem(row);
        m_order->insertItem(target, item);
        m_order->setCurrentRow(target);
    };
    connect(up, &QPushButton::clicked, this, [move] { move(-1); });
    connect(down, &QPushButton::clicked, this, [move] { move(+1); });
    auto* orderRow = new QHBoxLayout;
    orderRow->addWidget(m_order, 1);
    auto* orderButtons = new QVBoxLayout;
    orderButtons->addWidget(up);
    orderButtons->addWidget(down);
    orderButtons->addStretch();
    orderRow->addLayout(orderButtons);
    layout->addLayout(orderRow, 1);

    const auto check = [&](const char* name, const QString& text, bool checked) {
        auto* box = new QCheckBox(text);
        box->setObjectName(QString::fromLatin1(name));
        box->setChecked(checked);
        layout->addWidget(box);
        return box;
    };
    const core::WindowConfig& w = m_original.window;
    m_decorations = check("decorations", tr("Window decorations (title bar)"), w.decorations);
    m_skipTaskbar = check("skipTaskbar", tr("Keep out of the taskbar"), w.skipTaskbar);
    m_alwaysOnTop = check("alwaysOnTop", tr("Always on top"), w.alwaysOnTop);
    for (QCheckBox* box : {m_skipTaskbar, m_alwaysOnTop}) {
        box->setToolTip(tr("On Wayland: takes effect the next time qkrellm starts (it then uses "
                           "XWayland)"));
    }
    m_trayIcon = check("trayIcon", tr("Tray icon"), w.trayIcon);

    m_singleInstance =
        check("singleInstance", tr("Only one instance (starting it again shows this window)"),
              m_original.singleInstance);

    auto* look = new QFormLayout;
    m_theme = new QComboBox;
    m_theme->setObjectName(QStringLiteral("theme"));
    for (const std::string& name : themeNames()) {
        m_theme->addItem(QString::fromStdString(name), QString::fromStdString(name));
    }
    const QString current = QString::fromStdString(m_original.theme);
    if (m_theme->findData(current) < 0) { // deleted user theme: keep it, marked
        m_theme->addItem(current + tr(" (missing)"), current);
    }
    m_theme->setCurrentIndex(m_theme->findData(current));
    look->addRow(tr("Theme:"), m_theme);

    m_font = new QComboBox;
    m_font->setObjectName(QStringLiteral("font"));
    m_font->addItem(tr("Bitmap (light, fixed size)"), QStringLiteral("bitmap"));
    m_font->addItem(tr("System font"), QStringLiteral("system"));
    m_font->setCurrentIndex(m_original.font == core::FontKind::System ? 1 : 0);
    look->addRow(tr("Panel font:"), m_font);
    m_fontFamily = new QFontComboBox;
    m_fontFamily->setObjectName(QStringLiteral("fontFamily"));
    if (!m_original.fontFamily.empty()) {
        m_fontFamily->setCurrentFont(QFont(QString::fromStdString(m_original.fontFamily)));
    }
    connect(m_fontFamily, &QFontComboBox::currentFontChanged, this,
            [this] { m_fontFamilyChosen = true; });
    look->addRow(tr("Family:"), m_fontFamily);
    m_fontSize = new QSpinBox;
    m_fontSize->setObjectName(QStringLiteral("fontSize"));
    m_fontSize->setRange(core::kMinFontSize, core::kMaxFontSize);
    m_fontSize->setSuffix(tr(" px"));
    m_fontSize->setValue(m_original.fontSize);
    look->addRow(tr("Size:"), m_fontSize);
    const auto systemFont = [this] {
        const bool on = m_font->currentData().toString() == u"system";
        m_fontFamily->setEnabled(on);
        m_fontSize->setEnabled(on);
    };
    connect(m_font, &QComboBox::currentIndexChanged, this, systemFont);
    systemFont();

    m_dateFormat = new QLineEdit(QString::fromStdString(m_original.dateFormat));
    m_dateFormat->setObjectName(QStringLiteral("dateFormat"));
    m_timeFormat = new QLineEdit(QString::fromStdString(m_original.timeFormat));
    m_timeFormat->setObjectName(QStringLiteral("timeFormat"));
    m_clockPreview = new QLabel;
    m_clockPreview->setObjectName(QStringLiteral("clockPreview"));
    look->addRow(tr("Date format:"), m_dateFormat);
    look->addRow(tr("Time format:"), m_timeFormat);
    look->addRow(tr("Clock preview:"), m_clockPreview);
    const auto preview = [this] {
        const std::time_t now = std::time(nullptr);
        std::tm local{};
        ::localtime_r(&now, &local);
        std::array<char16_t, 64> buffer{};
        const auto show = [&](const QString& pattern) {
            const std::size_t n = core::ClockFormat(pattern).format(local, buffer);
            return QStringView(buffer.data(), static_cast<qsizetype>(n)).toString();
        };
        m_clockPreview->setText(show(m_dateFormat->text()) + QStringLiteral("   ") +
                                show(m_timeFormat->text()));
    };
    connect(m_dateFormat, &QLineEdit::textChanged, this, preview);
    connect(m_timeFormat, &QLineEdit::textChanged, this, preview);
    preview();
    layout->addLayout(look);
    return page;
}

QWidget* PreferencesDialog::kindPage(PanelKind kind)
{
    const core::PanelConfig& p = m_original.panel(kind);
    KindWidgets& k = m_kinds.at(static_cast<std::size_t>(kind));
    auto* page = new QWidget;
    auto* form = new QFormLayout(page);

    const bool charts = kind == PanelKind::Cpu || kind == PanelKind::Mem ||
                        kind == PanelKind::Swap || kind == PanelKind::Disk ||
                        kind == PanelKind::Net || kind == PanelKind::Sensors;
    const bool devices = !core::devicesKey(kind).empty();
    const bool labelled = !defaultLabel(kind).isEmpty();

    if (kind == PanelKind::Cpu) {
        k.aggregate = addCheck(form, kind, "aggregate", tr("All-CPU chart"), p.aggregate);
        k.perCpu = addCheck(form, kind, "perCpu", tr("One chart per CPU"), p.perCpu);
    }
    if (kind == PanelKind::Fs) {
        k.showBytes = addCheck(form, kind, "showBytes",
                               tr("Used space in bytes (rather than a percentage)"), p.showBytes);
    }
    if (kind == PanelKind::Mem || kind == PanelKind::Swap || kind == PanelKind::Fs) {
        k.showTotal =
            addCheck(form, kind, "showTotal", tr("Show the total (used / total)"), p.showTotal);
    }
    if (kind == PanelKind::Sensors) {
        k.fanUnit = addCheck(form, kind, "fanUnit", tr("Fan speed unit (rpm)"), p.fanUnit);
    }
    if (kind == PanelKind::Wifi) {
        k.percent = addCheck(form, kind, "percent", tr("Signal as a percentage (rather than dBm)"),
                             p.percent);
    }
    if (charts) {
        k.chart = addCheck(form, kind, "chart",
                           kind == PanelKind::Sensors ? tr("CPU temperature chart") : tr("Chart"),
                           p.chart);
        k.chartHeight = new QSpinBox;
        k.chartHeight->setObjectName(optionName(kind, "chartHeight"));
        k.chartHeight->setRange(0, core::kMaxChartHeight);
        k.chartHeight->setSpecialValueText(tr("theme default"));
        k.chartHeight->setSuffix(tr(" px"));
        k.chartHeight->setValue(p.chartHeight.value_or(0));
        form->addRow(tr("Chart height:"), k.chartHeight);
    }
    if (labelled) {
        k.label = new QLineEdit(QString::fromStdString(p.label));
        k.label->setObjectName(optionName(kind, "label"));
        k.label->setPlaceholderText(defaultLabel(kind));
        form->addRow(tr("Label:"), k.label);
    }
    if (devices) {
        k.automatic =
            addCheck(form, kind, "automatic", tr("Automatic selection"), p.devices.empty());
        k.devices = deviceTable(kind, page);
        form->addRow(k.devices);
        auto* up = new QPushButton(tr("Up"));
        up->setObjectName(optionName(kind, "up"));
        auto* down = new QPushButton(tr("Down"));
        down->setObjectName(optionName(kind, "down"));
        QTableWidget* table = k.devices;
        connect(up, &QPushButton::clicked, table, [table] { moveRow(table, -1); });
        connect(down, &QPushButton::clicked, table, [table] { moveRow(table, +1); });
        auto* buttons = new QHBoxLayout;
        buttons->addWidget(up);
        buttons->addWidget(down);
        buttons->addStretch();
        form->addRow(buttons);
        const auto sync = [table, up, down](bool automatic) {
            table->setEnabled(!automatic);
            up->setEnabled(!automatic);
            down->setEnabled(!automatic);
        };
        connect(k.automatic, &QCheckBox::toggled, this, sync);
        sync(k.automatic->isChecked());
    }
    // The form layout belongs to `page` (Qt parent ownership), which the caller adopts.
    return page; // NOLINT(clang-analyzer-cplusplus.NewDeleteLeaks)
}

QTableWidget* PreferencesDialog::deviceTable(PanelKind kind, QWidget* page)
{
    const core::PanelConfig& p = m_original.panel(kind);
    auto* table = new QTableWidget(0, 3, page);
    table->setObjectName(optionName(kind, "devices"));
    table->setHorizontalHeaderLabels({tr("Show"), tr("Name"), tr("Label")});
    table->verticalHeader()->hide();
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setSelectionMode(QAbstractItemView::SingleSelection);
    table->horizontalHeader()->setSectionResizeMode(kNameColumn, QHeaderView::Stretch);

    struct Entry
    {
        std::string name; ///< what qkrellm.conf stores
        QString text;     ///< what the user reads
        QString tip;
    };
    std::vector<Entry> known;
    switch (kind) {
    case PanelKind::Sensors:
        for (const auto& s : m_catalog.sensors) {
            known.push_back({
                .name = s.id,
                .text = QString::fromStdString(s.chip + " " + s.label),
                .tip = QString::fromStdString(s.id),
            });
        }
        break;
    case PanelKind::Fs:
        for (const auto& m : m_catalog.mounts) {
            known.push_back({
                .name = m.mountPoint,
                .text = QString::fromStdString(m.mountPoint),
                .tip = QString::fromStdString(m.fsType),
            });
        }
        break;
    case PanelKind::Wifi:
        for (const auto& name : m_catalog.wireless) {
            known.push_back({.name = name, .text = QString::fromStdString(name), .tip = {}});
        }
        break;
    default:
        for (const auto& name : m_catalog.interfaces) {
            known.push_back({.name = name, .text = QString::fromStdString(name), .tip = {}});
        }
        break;
    }

    const auto addRow = [table](const Entry& e, bool shown, const QString& label) {
        const int row = table->rowCount();
        table->insertRow(row);
        auto* show = new QTableWidgetItem;
        show->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsUserCheckable);
        show->setCheckState(shown ? Qt::Checked : Qt::Unchecked);
        auto* name = new QTableWidgetItem(e.text);
        name->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
        name->setData(Qt::UserRole, QString::fromStdString(e.name));
        name->setToolTip(e.tip);
        table->setItem(row, 0, show);
        table->setItem(row, kNameColumn, name);
        table->setItem(row, kLabelColumn, new QTableWidgetItem(label));
    };
    // Configured devices first, in their order (also those absent now: kept, not dropped).
    for (std::size_t i = 0; i < p.devices.size(); ++i) {
        const std::string& name = p.devices[i];
        const auto it = std::ranges::find(known, name, &Entry::name);
        Entry e = it != known.end() ? *it : Entry{.name = name, .text = {}, .tip = {}};
        if (it == known.end()) {
            e.text = QString::fromStdString(name) + tr(" (not present)");
        }
        const std::string_view label = p.deviceLabel(i);
        addRow(e, true, QString::fromUtf8(label.data(), static_cast<qsizetype>(label.size())));
    }
    for (const Entry& e : known) {
        if (std::ranges::find(p.devices, e.name) == p.devices.end()) {
            addRow(e, false, QString());
        }
    }
    return table;
}

core::Config PreferencesDialog::config() const
{
    core::Config c = m_original;
    c.order.clear();
    c.plugins.clear();
    std::optional<PanelKind> above;
    for (int row = 0; row < m_order->count(); ++row) {
        const QListWidgetItem* item = m_order->item(row);
        if (const QString plugin = item->data(kPluginRole).toString(); !plugin.isEmpty()) {
            if (item->checkState() == Qt::Checked) {
                c.plugins.push_back({.name = plugin.toStdString(), .after = above});
            }
            continue;
        }
        const auto kind = static_cast<PanelKind>(item->data(Qt::UserRole).toInt());
        c.order.push_back(kind);
        c.panel(kind).enabled = item->checkState() == Qt::Checked;
        above = kind;
    }
    for (const PluginWidgets& w : m_plugins) {
        if (w.found) {
            pluginSettingsInto(w, c.pluginSettings);
        }
    }
    c.window.decorations = m_decorations->isChecked();
    c.window.skipTaskbar = m_skipTaskbar->isChecked();
    c.window.alwaysOnTop = m_alwaysOnTop->isChecked();
    c.window.trayIcon = m_trayIcon->isChecked();
    c.singleInstance = m_singleInstance->isChecked();
    c.theme = m_theme->currentData().toString().toStdString();
    c.font = m_font->currentData().toString() == u"system" ? core::FontKind::System
                                                           : core::FontKind::Bitmap;
    if (m_fontFamilyChosen) {
        c.fontFamily = m_fontFamily->currentFont().family().toStdString();
    }
    c.fontSize = m_fontSize->value();
    const auto format = [](const QLineEdit* edit, const std::string& fallback) {
        const QString text = edit->text();
        return text.trimmed().isEmpty() ? fallback : text.toStdString();
    };
    c.dateFormat = format(m_dateFormat, core::Config{}.dateFormat);
    c.timeFormat = format(m_timeFormat, core::Config{}.timeFormat);

    for (std::size_t i = 0; i < core::kPanelKindCount; ++i) {
        const KindWidgets& k = m_kinds.at(i);
        core::PanelConfig& p = c.panels.at(i);
        const auto read = [](const QCheckBox* box, bool& out) {
            if (box != nullptr) {
                out = box->isChecked();
            }
        };
        read(k.aggregate, p.aggregate);
        read(k.perCpu, p.perCpu);
        read(k.chart, p.chart);
        read(k.showTotal, p.showTotal);
        read(k.showBytes, p.showBytes);
        read(k.fanUnit, p.fanUnit);
        read(k.percent, p.percent);
        if (k.chartHeight != nullptr) {
            const int h = k.chartHeight->value();
            p.chartHeight = h >= core::kMinChartHeight ? std::optional(h) : std::nullopt;
        }
        if (k.label != nullptr) {
            p.label = labelText(k.label->text());
        }
        if (k.devices != nullptr) {
            p.devices.clear();
            p.labels.clear();
            if (!k.automatic->isChecked()) {
                for (int row = 0; row < k.devices->rowCount(); ++row) {
                    if (k.devices->item(row, 0)->checkState() != Qt::Checked) {
                        continue;
                    }
                    p.devices.push_back(k.devices->item(row, kNameColumn)
                                            ->data(Qt::UserRole)
                                            .toString()
                                            .toStdString());
                    p.labels.push_back(labelText(k.devices->item(row, kLabelColumn)->text()));
                }
            }
        }
    }
    return c;
}

const core::DeviceCatalog::Plugin* PreferencesDialog::pluginInfo(const std::string& name) const
{
    const auto it = std::ranges::find(m_catalog.plugins, name, &core::DeviceCatalog::Plugin::name);
    return it == m_catalog.plugins.end() ? nullptr : &*it;
}

std::vector<std::string> PreferencesDialog::pluginNames() const
{
    std::vector<std::string> names;
    names.reserve(m_original.plugins.size() + m_catalog.plugins.size());
    for (const core::PluginPlacement& p : m_original.plugins) {
        names.push_back(p.name);
    }
    for (const auto& plugin : m_catalog.plugins) {
        if (std::ranges::find(names, plugin.name) == names.end()) {
            names.push_back(plugin.name);
        }
    }
    return names;
}

namespace {

/// What a plugin page widget shows, as setting text ("true", "12", "a, b").
QString fieldText(const QWidget* widget)
{
    if (const auto* box = qobject_cast<const QCheckBox*>(widget)) {
        return box->isChecked() ? QStringLiteral("true") : QStringLiteral("false");
    }
    if (const auto* spin = qobject_cast<const QSpinBox*>(widget)) {
        return QString::number(spin->value());
    }
    if (const auto* edit = qobject_cast<const QLineEdit*>(widget)) {
        return edit->text().trimmed();
    }
    return {};
}

} // namespace

QWidget* PreferencesDialog::pluginPage(const std::string& name)
{
    using Type = core::DeviceCatalog::PluginOption::Type;
    PluginWidgets w;
    w.name = name;
    auto* page = new QWidget;
    auto* form = new QFormLayout(page);
    const auto* info = pluginInfo(name);
    const auto settingsIt = m_original.pluginSettings.find(name);
    const core::PluginSettings none;
    const core::PluginSettings& settings =
        settingsIt != m_original.pluginSettings.end() ? settingsIt->second : none;
    const auto configured = [&](const std::string& key) -> const std::string* {
        const auto it = settings.find(key);
        return it != settings.end() ? &it->second : nullptr;
    };
    const auto objectName = [&](const std::string& key) {
        return QStringLiteral("plugin.%1.%2")
            .arg(QString::fromStdString(name), QString::fromStdString(key));
    };
    if (info == nullptr) {
        auto* text = new QLabel(tr("Not installed; its settings are kept as they are."));
        text->setWordWrap(true);
        form->addRow(text);
        m_plugins.push_back(std::move(w));
        return page; // NOLINT(clang-analyzer-cplusplus.NewDeleteLeaks): owned by the caller
    }
    w.found = true;
    if (!info->description.empty()) {
        auto* text = new QLabel(QString::fromStdString(info->description));
        text->setWordWrap(true);
        form->addRow(text);
    }
    const auto add = [&](const std::string& key, QWidget* widget, const QString& defaultText) {
        widget->setObjectName(objectName(key));
        // Edited by the user (not just shown): only then is the value written.
        const auto edited = [widget] { widget->setProperty(kEditedProperty, true); };
        if (const auto* box = qobject_cast<QCheckBox*>(widget)) {
            connect(box, &QCheckBox::toggled, widget, edited);
        } else if (const auto* spinBox = qobject_cast<QSpinBox*>(widget)) {
            connect(spinBox, &QSpinBox::valueChanged, widget, edited);
        } else if (const auto* edit = qobject_cast<QLineEdit*>(widget)) {
            connect(edit, &QLineEdit::textChanged, widget, edited);
        }
        w.fields.push_back({
            .key = key,
            .widget = widget,
            .defaultText = defaultText,
        });
    };
    // Values are read with the host's rules (core::parseSetting*): what the page shows is
    // what the plugin gets; an invalid value shows the default.
    const auto intValue = [&](const std::string& key, std::int64_t min, std::int64_t max,
                              std::int64_t fallback) {
        const std::string* text = configured(key);
        const auto n = text != nullptr ? core::parseSettingInt(*text) : std::nullopt;
        return n && *n >= min && *n <= max ? *n : fallback;
    };
    const auto boolValue = [&](const std::string& key, bool fallback) {
        const std::string* text = configured(key);
        const auto b = text != nullptr ? core::parseSettingBool(*text) : std::nullopt;
        return b.value_or(fallback);
    };
    const auto spin = [](int min, int max, std::int64_t value) {
        auto* box = new QSpinBox;
        box->setRange(min, max);
        box->setValue(static_cast<int>(value));
        return box;
    };

    // The host's own options, every plugin has them.
    auto* interval = spin(0, 3600, intValue("interval", 1, 3600, 0));
    interval->setSpecialValueText(tr("plugin default"));
    interval->setSuffix(tr(" s"));
    form->addRow(tr("Update every:"), interval);
    add("interval", interval, QStringLiteral("0"));
    auto* chart = new QCheckBox(tr("Charts"));
    chart->setChecked(boolValue("chart", true));
    form->addRow(chart);
    add("chart", chart, QStringLiteral("true"));
    const std::int64_t height = intValue("chartHeight", 0, core::kMaxChartHeight, 0);
    auto* chartHeight =
        spin(0, core::kMaxChartHeight, height > 0 && height < core::kMinChartHeight ? 0 : height);
    chartHeight->setSpecialValueText(tr("theme default"));
    chartHeight->setSuffix(tr(" px"));
    form->addRow(tr("Chart height:"), chartHeight);
    add("chartHeight", chartHeight, QStringLiteral("0"));
    const std::string* labels = configured("labels");
    auto* labelsEdit =
        new QLineEdit(labels != nullptr ? QString::fromStdString(*labels) : QString());
    labelsEdit->setPlaceholderText(tr("row=label, ..."));
    form->addRow(tr("Labels:"), labelsEdit);
    add("labels", labelsEdit, QString());

    // The plugin's own options.
    for (const auto& option : info->options) {
        const QString label = QString::fromStdString(option.label);
        switch (option.type) {
        case Type::Bool: {
            const bool def = core::parseSettingBool(option.defaultValue).value_or(false);
            auto* box = new QCheckBox(label);
            box->setChecked(boolValue(option.key, def));
            form->addRow(box);
            add(option.key, box, def ? QStringLiteral("true") : QStringLiteral("false"));
            break;
        }
        case Type::Int: {
            const std::int64_t def =
                core::parseSettingInt(option.defaultValue).value_or(option.min);
            auto* box = spin(static_cast<int>(option.min), static_cast<int>(option.max),
                             intValue(option.key, option.min, option.max, def));
            form->addRow(label + u':', box);
            add(option.key, box, QString::number(def));
            break;
        }
        default: {
            const std::string* text = configured(option.key);
            auto* edit = new QLineEdit(
                QString::fromStdString(text != nullptr ? *text : option.defaultValue));
            if (option.type == Type::StringList) {
                edit->setPlaceholderText(tr("item, item=label, ..."));
            }
            form->addRow(label + u':', edit);
            add(option.key, edit, QString::fromStdString(option.defaultValue).trimmed());
            break;
        }
        }
    }
    m_plugins.push_back(std::move(w));
    return page; // NOLINT(clang-analyzer-cplusplus.NewDeleteLeaks): owned by the caller
}

void PreferencesDialog::pluginSettingsInto(const PluginWidgets& w,
                                           std::map<std::string, core::PluginSettings>& all) const
{
    core::PluginSettings settings = all[w.name];
    for (const PluginField& field : w.fields) {
        const QString text = fieldText(field.widget);
        if (!field.widget->property(kEditedProperty).toBool()) {
            continue; // untouched: the file's text stays exactly as it was (even if invalid)
        }
        if (text == field.defaultText) {
            settings.erase(field.key);
        } else if (field.key == "chartHeight" && text.toInt() < core::kMinChartHeight) {
            settings[field.key] = std::to_string(core::kMinChartHeight);
        } else {
            settings[field.key] = text.toStdString();
        }
    }
    if (settings.empty()) {
        all.erase(w.name);
    } else {
        all[w.name] = std::move(settings);
    }
}

} // namespace qk::ui
