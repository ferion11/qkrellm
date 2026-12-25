// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/metricregistry.h"
#include "ui/chartwidget.h"
#include "ui/textformat.h"
#include "ui/theme.h"

#include <QImage>
#include <QPixmap>
#include <QSize>
#include <QString>
#include <QWidget>

#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <tuple>
#include <vector>

namespace qk::ui {

class TextRenderer;

/// How the header value (right side) is written.
enum class ValueFormat : std::uint8_t {
    Percent,       ///< Fraction metric -> "nn%"
    Celsius,       ///< temperature -> "54°C"
    Rpm,           ///< fan speed -> "2400rpm"
    Bytes,         ///< Bytes metric -> "3.2G"; with PanelSpec::totalMetric "3.2G / 62G" if it fits
    Number,        ///< rounded integer without unit -> "5300"
    Dbm,           ///< signal level -> "-73dBm"
    SignalPercent, ///< signal level in dBm -> "54%"
    Hertz,         ///< frequency -> "3.2GHz"
    Milliseconds,  ///< time -> "12ms"
};

/// A picture for a panel (plugin IMAGE rows), as handed over: PNG file bytes or tight RGBA
/// pixels (R, G, B, A, straight alpha). `bytes` is only valid during the call that returns
/// it; `generation` grows on every change, so the panel decodes once per change.
struct PanelImage
{
    enum class Kind : std::uint8_t { None, Png, Rgba };
    Kind kind = Kind::None;
    int width = 0; ///< Rgba
    int height = 0;
    // NOLINTNEXTLINE(readability-redundant-member-init): GCC's designated-init warning
    std::span<const std::uint8_t> bytes{};
    std::uint64_t generation = 0;
};

// The `{}` initializers keep GCC's -Wmissing-field-initializers quiet for designated
// initializers that omit optional members; clang-tidy calls them redundant.
// NOLINTBEGIN(readability-redundant-member-init)
struct PanelSpec
{
    QString label{};                                 ///< left side of the header, e.g. "CPU"
    std::optional<core::MetricHandle> valueMetric{}; ///< shown on the right of the header
    ValueFormat valueFormat = ValueFormat::Percent;
    std::optional<core::MetricHandle> totalMetric{}; ///< Bytes only: appended as " / total"
    std::vector<ChartSeries> series{};               ///< empty = header only
    /// Optional dynamic texts, called at every refresh (must not allocate): they override
    /// `label` and the formatted value respectively. Empty return = draw nothing.
    std::function<QStringView(TextBuffer&)> labelText{};
    std::function<QStringView(TextBuffer&)> valueText{};
    ChartScale chartScale = ChartScale::Fixed;
    double chartMaximum = 1.0;                 ///< full height for ChartScale::Fixed
    int chartHeight = 0;                       ///< px; 0 = Theme::chartHeight
    ChartScaleLabel chartScaleLabel = nullptr; ///< automatic scales: label format
    /// Set: a picture row instead of header and chart, `imageSize` logical px, drawn centred
    /// on the window background. Called at every refresh (must not allocate).
    std::function<PanelImage()> image{};
    QSize imageSize{};
};
// NOLINTEND(readability-redundant-member-init)

/// One monitor in the stack: a text header (label + current value) over an optional chart.
class Panel final : public QWidget
{
    Q_OBJECT

public:
    Panel(const core::MetricRegistry& registry, PanelSpec spec, const TextRenderer& text,
          const Theme& theme, QWidget* parent = nullptr);

    /// Repaints after new samples (header value and chart).
    void refresh();

    [[nodiscard]] QSize sizeHint() const override;
    [[nodiscard]] ChartWidget* chart() const { return m_chart; }
    /// The fixed header label (PanelSpec::label); dynamic labels come from labelText.
    [[nodiscard]] const QString& label() const { return m_label; }
    /// The value shows "used / total" when it fits (PanelSpec::totalMetric set).
    [[nodiscard]] bool showsTotal() const { return m_totalMetric.has_value(); }
    [[nodiscard]] ValueFormat valueFormat() const { return m_valueFormat; }
    /// Picture rows: decodes so far (tests); the picture as last painted, in device px
    /// (tests).
    [[nodiscard]] int imageDecodes() const { return m_imageDecodes; }
    [[nodiscard]] QSize imagePixelSize() const { return m_pixmap.size(); }
    /// Tests: the device pixel ratio the picture is scaled for (0 = the widget's own).
    void setDevicePixelRatioForTesting(double ratio) { m_ratioForTesting = ratio; }

protected:
    void paintEvent(QPaintEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;

private:
    struct HeaderText
    {
        QStringView label;
        QStringView value;
    };
    /// Last header texts painted, to skip repaints when nothing changed.
    struct ShownText
    {
        static constexpr std::size_t kCapacity = std::tuple_size_v<TextBuffer>;
        TextBuffer chars{};
        std::size_t size = 0;
        /// Stores `text`; true if it differs from the stored one.
        bool update(QStringView text);
        [[nodiscard]] QStringView view() const
        {
            return {chars.data(), static_cast<qsizetype>(size)};
        }
    };

    [[nodiscard]] HeaderText headerText(TextBuffer& labelBuffer, TextBuffer& valueBuffer) const;
    void refreshImage();
    void scaleImage();
    [[nodiscard]] double pixelRatio() const;
    [[nodiscard]] int headerHeight() const;
    [[nodiscard]] std::optional<float> latest(std::optional<core::MetricHandle> metric) const;

    const core::MetricRegistry* m_registry;
    QString m_label;
    std::optional<core::MetricHandle> m_valueMetric;
    ValueFormat m_valueFormat;
    std::optional<core::MetricHandle> m_totalMetric;
    std::function<QStringView(TextBuffer&)> m_labelText;
    std::function<QStringView(TextBuffer&)> m_valueText;
    const TextRenderer* m_text;
    const Theme* m_theme;
    ChartWidget* m_chart = nullptr; // child, owned by Qt parent
    ShownText m_shownLabel;
    ShownText m_shownValue;
    /// m_shownLabel/m_shownValue hold the texts for the current size: paint reuses them
    /// instead of formatting again. False until the first refresh and after a resize (the
    /// bytes value depends on the width).
    bool m_shownValid = false;

    // Picture rows.
    std::function<PanelImage()> m_image;
    QSize m_imageSize;
    QImage m_source;                     ///< decoded picture, full size
    QPixmap m_pixmap;                    ///< m_source scaled for m_pixmapRatio (at paint)
    std::uint64_t m_imageGeneration = 0; ///< of the picture in m_pixmap (0 = none yet)
    double m_pixmapRatio = 0.0;
    double m_ratioForTesting = 0.0;
    int m_imageDecodes = 0;
    bool m_imageWarned = false;
};

} // namespace qk::ui
