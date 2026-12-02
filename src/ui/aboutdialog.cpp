// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/aboutdialog.h"

#include "core/version.h"

#include <qkrellm/plugin.h>

#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QVBoxLayout>

namespace qk::ui {

AboutDialog::AboutDialog(const QIcon& icon, QWidget* parent)
    : QDialog(parent)
{
    setWindowTitle(tr("About qkrellm"));
    setWindowIcon(icon);

    auto* iconLabel = new QLabel(this);
    iconLabel->setPixmap(icon.pixmap(64, 64));
    iconLabel->setAlignment(Qt::AlignTop);

    auto* version = new QLabel(this);
    version->setObjectName(QStringLiteral("version"));
    version->setTextFormat(Qt::RichText);
    version->setText(QStringLiteral("<b>qkrellm</b> %1<br>%2")
                         .arg(core::versionString().toHtmlEscaped(),
                              tr("A lightweight system monitor in the spirit of GKrellM.")));
    version->setTextInteractionFlags(Qt::TextSelectableByMouse);

    auto* details = new QLabel(this);
    details->setObjectName(QStringLiteral("details"));
    details->setTextFormat(Qt::RichText);
    details->setOpenExternalLinks(true);
    const QString page = QStringLiteral("https://github.com/ferion11/qkrellm");
    details->setText(
        QStringLiteral("Qt %1<br>%2<br>%3<br><a href=\"%4\">%4</a>")
            .arg(QString::fromLatin1(qVersion()),
                 tr("Plugin ABI %1.%2").arg(QK_ABI_VERSION_MAJOR).arg(QK_ABI_VERSION_MINOR),
                 tr("Licence: %1").arg(QStringLiteral("GPL-3.0-or-later")), page));

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    auto* text = new QVBoxLayout;
    text->addWidget(version);
    text->addSpacing(8);
    text->addWidget(details);
    text->addStretch();
    auto* top = new QHBoxLayout;
    top->addWidget(iconLabel);
    top->addSpacing(12);
    top->addLayout(text);
    auto* layout = new QVBoxLayout(this);
    layout->addLayout(top);
    layout->addWidget(buttons);
    layout->setSizeConstraint(QLayout::SetFixedSize);
}

} // namespace qk::ui
