// Copyright 2017-2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv2 or any later version
// Refer to the misc/licenses/gplv2.txt file included.

#include <QDesktopServices>
#include <QIcon>
#include <QPushButton>
#include <QUrl>
#include "aboutdialog.h"
#include "common/scm_rev.h"
#include "ui_aboutdialog.h"

AboutDialog::AboutDialog(QWidget* parent)
    : QDialog(parent, Qt::WindowTitleHint | Qt::WindowCloseButtonHint | Qt::WindowSystemMenuHint),
      ui(std::make_unique<Ui::AboutDialog>()) {
    ui->setupUi(this);
    auto* support = ui->buttonBox->addButton(tr("Support the Project"), QDialogButtonBox::ActionRole);
    support->setFlat(true);
    support->setAutoDefault(false);
    connect(support, &QPushButton::clicked, this, [] {
        QDesktopServices::openUrl(QUrl(QStringLiteral("https://paypal.me/pixelsinyapocket")));
    });

    ui->labelBuildInfo->setText(ui->labelBuildInfo->text().arg(
        QCoreApplication::applicationVersion(), QString::fromUtf8(Common::g_scm_branch),
        QString::fromUtf8(Common::g_scm_desc), QString::fromUtf8(Common::g_build_date).left(10),
        QString::fromUtf8(Common::g_build_variant)));
}

AboutDialog::~AboutDialog() = default;
