// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/chartwidget.h"

#include "ui/textformat.h"
#include "ui/textrenderer.h"

#include <QPaintEvent>
#include <QPainter>

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <utility>

namespace qk::ui {

namespace {
constexpr int kMinimumWidth = 32;
constexpr double kMinAutoScale = 1024.0;
} // namespace

double chartAutoScale(double maximum)
{
    double scale = kMinAutoScale;
    while (scale < maximum && scale < 1e300) { // NaN compares false: stays at the floor
        scale *= 2.0;
    }
    return scale;
}

double chartDecimalScale(double maximum)
{
    if (!(maximum > 0.0) || !std::isfinite(maximum)) {
        return 1.0;
    }
    const double step = std::pow(10.0, std::floor(std::log10(maximum)));
    for (const double m : {1.0, 2.0, 5.0}) {
        if (m * step >= maximum) {
            return m * step;
        }
    }
    return 10.0 * step;
}

ChartWidget::ChartWidget(const core::MetricRegistry& registry, std::vector<ChartSeries> series,
                         const Theme& theme, ChartScale scale, double fixedMaximum,
                         const TextRenderer* text, QWidget* parent, int height,
                         ChartScaleLabel labelFormat)
    : QWidget(parent)
    , m_registry(&registry)
    , m_series(std::move(series))
    , m_theme(&theme)
    , m_scale(scale)
    , m_fixedMaximum(fixedMaximum > 0.0 ? fixedMaximum : 1.0)
    , m_text(text)
    , m_height(height > 0 ? height : theme.chartHeight)
    , m_scaleLabel(labelFormat)
{
    setAttribute(Qt::WA_OpaquePaintEvent);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
}

QSize ChartWidget::sizeHint() const
{
    return {m_theme->panelWidth, m_height};
}

QSize ChartWidget::minimumSizeHint() const
{
    return {kMinimumWidth, m_height};
}

float ChartWidget::sampleAt(const ChartSeries& series, std::size_t age) const
{
    const auto& history = m_registry->history(series.metric);
    const float value = history[history.size() - 1 - age];
    return std::isnan(value) ? 0.0F : std::max(value, 0.0F);
}

template<typename Bar>
double ChartWidget::layoutBars(const Bar& bar, int xMin, int xMax) const
{
    const int w = width();
    const int h = height();
    std::size_t samples = m_registry->historyLength();
    for (const ChartSeries& s : m_series) {
        samples = std::min(samples, m_registry->history(s.metric).size());
    }
    const auto columns = std::min(samples, static_cast<std::size_t>(std::max(w, 0)));

    double scale = m_fixedMaximum;
    if (m_scale != ChartScale::Fixed) {
        double maximum = 0.0;
        for (std::size_t k = 0; k < columns; ++k) {
            double stacked = 0.0;
            for (const ChartSeries& s : m_series) {
                stacked += static_cast<double>(sampleAt(s, k));
            }
            maximum = std::max(maximum, stacked);
        }
        scale = m_scale == ChartScale::Auto ? chartAutoScale(maximum) : chartDecimalScale(maximum);
    }

    for (std::size_t k = 0; k < columns; ++k) {
        const int x = w - 1 - static_cast<int>(k);
        if (x < xMin || x > xMax) {
            continue;
        }
        int stacked = 0;
        for (const ChartSeries& s : m_series) {
            const double value = std::min(static_cast<double>(sampleAt(s, k)) / scale, 1.0);
            const int height = std::min(static_cast<int>(std::lround(value * h)), h - stacked);
            if (height > 0) {
                bar(x, h - stacked - height, height, s.color);
                stacked += height;
            }
        }
    }
    return scale;
}

void ChartWidget::refresh()
{
    // FNV-1a over everything the paint depends on. Scrolling a chart whose visible bars are
    // all alike (idle link, steady memory) yields the same pixels: skip that repaint.
    constexpr std::uint64_t kOffset = 14695981039346656037ULL;
    constexpr std::uint64_t kPrime = 1099511628211ULL;
    std::uint64_t hash = kOffset;
    const auto mix = [&hash](std::uint64_t v) {
        hash ^= v;
        hash *= kPrime;
    };
    const double scale = layoutBars([&](int x, int y, int height, const QColor& color) {
        mix(static_cast<std::uint64_t>(x));
        mix(static_cast<std::uint64_t>(y));
        mix(static_cast<std::uint64_t>(height));
        mix(static_cast<std::uint64_t>(color.rgba()));
    });
    mix(std::bit_cast<std::uint64_t>(scale));
    mix((static_cast<std::uint64_t>(width()) << 32U) | static_cast<std::uint32_t>(height()));

    if (hash == m_contentKey) {
        return; // identical frame: what is on screen is already right
    }
    m_contentKey = hash;
    // A full repaint, not QWidget::scroll(-1, 0) plus the new column: measured A/B on a
    // 70 px panel (xcb, 12 runs each) the CPU is the same, while scrolling made Qt allocate
    // ~80 more times per tick (QRegion, backing-store bookkeeping) and needed more state.
    update();
}

QStringView ChartWidget::scaleLabel(TextBuffer& buffer, double scale) const
{
    if (m_scaleLabel != nullptr) {
        return m_scaleLabel(buffer, static_cast<float>(scale));
    }
    return m_scale == ChartScale::Auto ? formatBytes(buffer, scale) : QStringView();
}

QRect ChartWidget::scaleLabelRect(double scale) const
{
    TextBuffer buffer{};
    const int labelWidth = m_text->horizontalAdvance(scaleLabel(buffer, scale));
    return {0, 0, labelWidth + 2, m_text->lineHeight()};
}

void ChartWidget::paintEvent(QPaintEvent* event)
{
    const QRect dirty = event->rect();
    QPainter painter(this);
    painter.fillRect(dirty, m_theme->chartBackground);
    painter.fillRect(dirty.left(), height() / 2, dirty.width(), 1, m_theme->chartGrid); // 50 %
    const double scale =
        layoutBars([&painter](int x, int y, int height,
                              const QColor& color) { painter.fillRect(x, y, 1, height, color); },
                   dirty.left(), dirty.right());
    m_lastScale = scale;

    if (m_scale != ChartScale::Fixed && m_text != nullptr &&
        dirty.intersects(scaleLabelRect(scale))) {
        TextBuffer buffer{};
        if (const QStringView label = scaleLabel(buffer, scale); !label.isEmpty()) {
            m_text->draw(painter, QPoint(1, 0), label, m_theme->dimText);
        }
    }
}

} // namespace qk::ui
