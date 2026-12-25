// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/panel.h"

#include "ui/textformat.h"
#include "ui/textrenderer.h"

#include <QImage>
#include <QPaintEvent>
#include <QPainter>
#include <QVBoxLayout>

#include <algorithm>
#include <span>
#include <utility>

namespace qk::ui {

Panel::Panel(const core::MetricRegistry& registry, PanelSpec spec, const TextRenderer& text,
             const Theme& theme, QWidget* parent)
    : QWidget(parent)
    , m_registry(&registry)
    , m_label(std::move(spec.label))
    , m_valueMetric(spec.valueMetric)
    , m_valueFormat(spec.valueFormat)
    , m_totalMetric(spec.totalMetric)
    , m_labelText(std::move(spec.labelText))
    , m_valueText(std::move(spec.valueText))
    , m_text(&text)
    , m_theme(&theme)
    , m_image(std::move(spec.image))
    , m_imageSize(spec.imageSize)
{
    setAttribute(Qt::WA_OpaquePaintEvent);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, m_image ? 0 : headerHeight(), 0, 0);
    layout->setSpacing(0);
    if (!spec.series.empty() && !m_image) {
        m_chart =
            new ChartWidget(registry, std::move(spec.series), theme, spec.chartScale,
                            spec.chartMaximum, &text, this, spec.chartHeight, spec.chartScaleLabel);
        layout->addWidget(m_chart);
    }
}

int Panel::headerHeight() const
{
    return m_text->lineHeight() + (2 * m_theme->panelPadding);
}

QSize Panel::sizeHint() const
{
    if (m_image) {
        return {m_theme->panelWidth, m_imageSize.height() + (2 * m_theme->panelPadding)};
    }
    const int chartHeight = m_chart != nullptr ? m_chart->sizeHint().height() : 0;
    return {m_theme->panelWidth, headerHeight() + chartHeight};
}

void Panel::refresh()
{
    if (m_image) {
        refreshImage();
        return;
    }
    // Charts repaint when their bars change; the header only when its text changed
    // (most header-only rows change every few seconds at most).
    if (m_chart != nullptr) {
        m_chart->refresh();
    }
    TextBuffer labelBuffer{};
    TextBuffer buffer{};
    const auto [label, value] = headerText(labelBuffer, buffer);
    const bool labelChanged = m_shownLabel.update(label); // both must run: no short-circuit
    const bool valueChanged = m_shownValue.update(value);
    const bool wasValid = std::exchange(m_shownValid, true);
    if (labelChanged || valueChanged || !wasValid) {
        update(0, 0, width(), headerHeight());
    }
}

double Panel::pixelRatio() const
{
    return m_ratioForTesting > 0.0 ? m_ratioForTesting : devicePixelRatioF();
}

void Panel::refreshImage()
{
    const PanelImage image = m_image();
    if (image.generation == m_imageGeneration) {
        return; // unchanged: nothing decoded, nothing allocated
    }
    m_imageGeneration = image.generation;
    m_source = QImage();
    m_pixmap = QPixmap();
    if (image.kind != PanelImage::Kind::None) {
        ++m_imageDecodes;
        if (image.kind == PanelImage::Kind::Png) {
            m_source.loadFromData(image.bytes.data(), static_cast<int>(image.bytes.size()), "PNG");
        } else if (image.width > 0 && image.height > 0 &&
                   image.bytes.size() >= std::size_t{4} * static_cast<std::size_t>(image.width) *
                                             static_cast<std::size_t>(image.height)) {
            m_source =
                QImage(image.bytes.data(), image.width, image.height, qsizetype{4} * image.width,
                       QImage::Format_RGBA8888)
                    .copy(); // the bytes are only valid during this call
        }
        if (m_source.isNull() && !std::exchange(m_imageWarned, true)) {
            qWarning("qkrellm: picture of '%s' cannot be decoded", qPrintable(m_label));
        }
    }
    update();
}

void Panel::scaleImage()
{
    // Here and not in refresh(): reading the device pixel ratio may allocate, and painting
    // follows any screen change (another ratio) anyway.
    const double ratio = pixelRatio();
    if (m_source.isNull() || (!m_pixmap.isNull() && ratio == m_pixmapRatio)) {
        return;
    }
    const QSize target = (QSizeF(m_imageSize) * ratio).toSize();
    m_pixmap =
        QPixmap::fromImage(m_source.scaled(target, Qt::KeepAspectRatio, Qt::SmoothTransformation));
    m_pixmap.setDevicePixelRatio(ratio);
    m_pixmapRatio = ratio;
}

bool Panel::ShownText::update(QStringView text)
{
    const auto n = static_cast<std::size_t>(std::min<qsizetype>(text.size(), kCapacity));
    const std::span<const char16_t> incoming(text.utf16(), n);
    if (n == size && std::ranges::equal(incoming, std::span(chars).first(n))) {
        return false;
    }
    std::ranges::copy(incoming, chars.begin());
    size = n;
    return true;
}

Panel::HeaderText Panel::headerText(TextBuffer& labelBuffer, TextBuffer& buffer) const
{
    const int pad = m_theme->panelPadding;
    const QStringView label = m_labelText ? m_labelText(labelBuffer) : QStringView(m_label);
    QStringView value;
    if (m_valueText) {
        value = m_valueText(buffer);
    } else if (m_valueMetric) {
        switch (m_valueFormat) {
        case ValueFormat::Percent:
            value = formatPercent(buffer, latest(m_valueMetric));
            break;
        case ValueFormat::Celsius:
            value = formatCelsius(buffer, latest(m_valueMetric));
            break;
        case ValueFormat::Rpm:
            value = formatRpm(buffer, latest(m_valueMetric));
            break;
        case ValueFormat::Number:
            value = formatNumber(buffer, latest(m_valueMetric));
            break;
        case ValueFormat::Dbm:
            value = formatDbm(buffer, latest(m_valueMetric));
            break;
        case ValueFormat::SignalPercent:
            value = formatSignalPercent(buffer, latest(m_valueMetric));
            break;
        case ValueFormat::Hertz:
            value = formatHertz(buffer, latest(m_valueMetric));
            break;
        case ValueFormat::Milliseconds:
            value = formatMilliseconds(buffer, latest(m_valueMetric));
            break;
        case ValueFormat::Bytes:
            if (m_totalMetric) {
                value = formatBytesOf(buffer, latest(m_valueMetric), latest(m_totalMetric));
                // Narrow panel, it would collide with the label: without the spaces, then
                // just "used".
                const int room = width() - (3 * pad) - m_text->horizontalAdvance(label);
                if (m_text->horizontalAdvance(value) > room) {
                    value = formatBytesOf(buffer, latest(m_valueMetric), latest(m_totalMetric),
                                          Divider::Compact);
                }
                if (m_text->horizontalAdvance(value) > room) {
                    value = formatBytes(buffer, latest(m_valueMetric));
                }
            } else {
                value = formatBytes(buffer, latest(m_valueMetric));
            }
            break;
        }
    }
    return {.label = label, .value = value};
}

void Panel::paintEvent(QPaintEvent* /*event*/)
{
    QPainter painter(this);
    if (m_image) {
        painter.fillRect(rect(), m_theme->windowBackground);
        scaleImage();
        if (!m_pixmap.isNull()) {
            const QSizeF size = m_pixmap.deviceIndependentSize();
            painter.drawPixmap(
                QPointF((width() - size.width()) / 2.0, (height() - size.height()) / 2.0),
                m_pixmap);
        }
        return;
    }
    const int header = headerHeight();
    painter.fillRect(0, 0, width(), header, m_theme->windowBackground);

    const int pad = m_theme->panelPadding;
    int labelRight = width() - pad; // the label is clipped so it never runs under the value
    TextBuffer labelBuffer{};
    TextBuffer buffer{};
    HeaderText text{.label = m_shownLabel.view(), .value = m_shownValue.view()};
    if (!m_shownValid) { // painted before any refresh (first show, grab) or just resized
        text = headerText(labelBuffer, buffer);
    }
    const auto [label, value] = text;
    if (!value.isEmpty()) {
        const int valueLeft = width() - pad - m_text->horizontalAdvance(value);
        m_text->draw(painter, QPoint(valueLeft, pad), value, m_theme->text);
        labelRight = valueLeft - pad;
    }

    // Clip only a label that would run under the value (QPainter allocates clip state).
    if (pad + m_text->horizontalAdvance(label) > labelRight) {
        painter.setClipRect(0, 0, std::max(labelRight, 0), header);
    }
    m_text->draw(painter, QPoint(pad, pad), label, m_theme->dimText);
}

void Panel::resizeEvent(QResizeEvent* event)
{
    m_shownValid = false;
    QWidget::resizeEvent(event);
}

std::optional<float> Panel::latest(std::optional<core::MetricHandle> metric) const
{
    if (!metric) {
        return std::nullopt;
    }
    const auto& history = m_registry->history(*metric);
    return history.empty() ? std::nullopt : std::optional(history.latest());
}

} // namespace qk::ui
