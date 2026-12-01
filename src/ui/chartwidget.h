// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/metricregistry.h"
#include "ui/theme.h"

#include <QColor>
#include <QStringView>
#include <QWidget>

#include <array>
#include <climits>
#include <cstdint>
#include <optional>
#include <vector>

namespace qk::ui {

class TextRenderer;

struct ChartSeries
{
    core::MetricHandle metric = 0; ///< any value >= 0, drawn relative to the chart's scale
    QColor color;
};

/// What full chart height means (ADR 0012).
enum class ChartScale : std::uint8_t {
    Fixed,       ///< full height = a given maximum (1.0 for fractions, 100 for °C)
    Auto,        ///< power-of-two ceiling of the visible stacked maximum (rates, bytes/s)
    AutoDecimal, ///< 1-2-5 ceiling of the visible stacked maximum (plugin values: ms, Hz...)
};

/// Formats the scale of an automatic chart for its top-left label ("20ms"), like the
/// textformat.h functions; nullptr = bytes for Auto, no label for AutoDecimal.
using ChartScaleLabel = QStringView (*)(std::array<char16_t, 32>&, std::optional<float>);

/// Smallest 1, 2 or 5 × 10^n >= `maximum`; 1 for zero, negative or NaN.
[[nodiscard]] double chartDecimalScale(double maximum);

/// ADR 0012: smallest power of two >= `maximum`, at least 1024 (1 KiB). NaN/negative -> 1024.
[[nodiscard]] double chartAutoScale(double maximum);

/// Scrolling history chart: one column per sample, newest at the right edge. Series are
/// stacked bottom-up in the order given (their sum is clipped at the top). Painting reads
/// the registry's ring buffers directly and uses only fillRect: no per-frame allocation.
/// With ChartScale::Auto and a text renderer, the current scale is drawn top-left.
class ChartWidget final : public QWidget
{
    Q_OBJECT

public:
    ChartWidget(const core::MetricRegistry& registry, std::vector<ChartSeries> series,
                const Theme& theme, ChartScale scale = ChartScale::Fixed, double fixedMaximum = 1.0,
                const TextRenderer* text = nullptr, QWidget* parent = nullptr, int height = 0,
                ChartScaleLabel labelFormat = nullptr);

    [[nodiscard]] QSize sizeHint() const override;
    [[nodiscard]] QSize minimumSizeHint() const override;
    /// Schedules a repaint after new samples, unless the chart would look exactly the same
    /// (hash of the bars, scale and size). No allocation.
    void refresh();

    /// Full-height value used by the last paint (the fixed maximum for ChartScale::Fixed).
    [[nodiscard]] double lastScale() const { return m_lastScale; }

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    [[nodiscard]] float sampleAt(const ChartSeries& series, std::size_t age) const;
    /// Calls bar(x, y, height, color) for every bar in columns [xMin, xMax]; returns the
    /// scale used (computed over all visible columns).
    template<typename Bar>
    double layoutBars(const Bar& bar, int xMin = 0, int xMax = INT_MAX) const;
    [[nodiscard]] QRect scaleLabelRect(double scale) const;
    [[nodiscard]] QStringView scaleLabel(std::array<char16_t, 32>& buffer, double scale) const;

    const core::MetricRegistry* m_registry;
    std::vector<ChartSeries> m_series;
    const Theme* m_theme;
    ChartScale m_scale;
    double m_fixedMaximum;
    const TextRenderer* m_text;
    int m_height; ///< px; from the theme when constructed with 0
    ChartScaleLabel m_scaleLabel;
    double m_lastScale = 1.0;
    std::uint64_t m_contentKey = 0; ///< what the last refresh() scheduled for painting
};

} // namespace qk::ui
