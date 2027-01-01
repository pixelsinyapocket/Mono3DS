// Copyright 2022-2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

// Copyright 2020 yuzu Emulator Project
// Licensed under GPLv2 or any later version
// Refer to the misc/licenses/gplv2.txt file included.

#include "common/mono_settings.h"
#include "core/frontend/mono_oot.h"
#include <utility>
#include <vector>
#include <QComboBox>
#include <QFormLayout>
#include <QLabel>
#include <QSpinBox>
#include <QScrollArea>
#include <QMessageBox>
#include <QPushButton>
#include <QString>
#include <fmt/format.h>
#include "citra_qt/configuration/config.h"
#include "citra_qt/configuration/configure_audio.h"
#include "citra_qt/configuration/configure_cheats.h"
#include "citra_qt/configuration/configure_debug.h"
#include "citra_qt/configuration/configure_enhancements.h"
#include "citra_qt/configuration/configure_general.h"
#include "citra_qt/configuration/configure_graphics.h"
#include "citra_qt/configuration/configure_layout.h"
#include "citra_qt/configuration/configure_per_game.h"
#include "citra_qt/configuration/mono_profile_editor.h"
#include "citra_qt/configuration/configure_system.h"
#include "citra_qt/util/util.h"
#include "common/file_util.h"
#include "core/core.h"
#include "core/loader/loader.h"
#include "core/loader/smdh.h"
#include "ui_configure_per_game.h"

ConfigurePerGame::ConfigurePerGame(QWidget* parent, u64 title_id_, const QString& file_name,
                                   QString gl_renderer, std::span<const QString> physical_devices,
                                   Core::System& system_)
    : QDialog(parent), ui(std::make_unique<Ui::ConfigurePerGame>()),
      filename{file_name.toStdString()}, title_id{title_id_}, system{system_} {
    const auto config_file_name = title_id == 0 ? std::string(FileUtil::GetFilename(filename))
                                                : fmt::format("{:016X}", title_id);
    game_config = std::make_unique<QtConfig>(config_file_name, QtConfig::ConfigType::PerGameConfig);

    const bool is_powered_on = system.IsPoweredOn();
    audio_tab = std::make_unique<ConfigureAudio>(is_powered_on, this);
    general_tab = std::make_unique<ConfigureGeneral>(this);
    enhancements_tab = std::make_unique<ConfigureEnhancements>(this);
    layout_tab = std::make_unique<ConfigureLayout>(this);
    graphics_tab =
        std::make_unique<ConfigureGraphics>(gl_renderer, physical_devices, is_powered_on, this);
    system_tab = std::make_unique<ConfigureSystem>(system, this);
    debug_tab = std::make_unique<ConfigureDebug>(is_powered_on, this);
    cheat_tab = std::make_unique<ConfigureCheats>(system.CheatEngine(), title_id, this);

    ui->setupUi(this);

    ui->tabWidget->addTab(general_tab.get(), tr("General"));
    ui->tabWidget->addTab(system_tab.get(), tr("System"));
    ui->tabWidget->addTab(enhancements_tab.get(), tr("Enhancements"));
    ui->tabWidget->addTab(layout_tab.get(), tr("Layout"));
    ui->tabWidget->addTab(graphics_tab.get(), tr("Graphics"));
    ui->tabWidget->addTab(audio_tab.get(), tr("Audio"));
    ui->tabWidget->addTab(debug_tab.get(), tr("Debug"));
    ui->tabWidget->addTab(cheat_tab.get(), tr("Cheats"));

    auto* mono = new QWidget(this);
    auto* form = new QFormLayout(mono);
    form->setRowWrapPolicy(QFormLayout::WrapLongRows);
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    mono->setStyleSheet(QStringLiteral(
        "QComboBox,QSpinBox,QPushButton,QLineEdit {min-height:1.65em;}"
        "QComboBox:focus,QSpinBox:focus,QPushButton:focus,QLineEdit:focus {"
        "border:2px solid #177ac0;border-radius:5px;}"));
    const auto section = [form, mono](const QString& heading, const QString& detail) {
        auto* title = new QLabel(heading, mono);
        title->setStyleSheet(QStringLiteral("font-weight:600;padding-top:8px;"));
        form->addRow(title);
        auto* label = new QLabel(detail, mono);
        label->setWordWrap(true);
        form->addRow(label);
    };
    profile_editor = new MonoProfileEditor(mono);
    form->addRow(profile_editor);
    auto* hint = new QLabel(tr("Use the Mono3DS layout with stereo off. Changes apply to this game only."), mono);
    hint->setWordWrap(true);
    form->addRow(hint);
    const auto choice = [&](Mono3DS::Option id, const QString& label, const QStringList& items) {
        auto* box = new QComboBox(mono);
        box->setObjectName(QString::fromStdString(Mono3DS::options[id].GetLabel()));
        box->addItems(items);
        box->setCurrentIndex(Mono3DS::options[id].GetValue());
        form->addRow(label, box);
        return box;
    };
    const auto percent = [&](Mono3DS::Option id, const QString& label, int low, int high) {
        auto* box = new QSpinBox(mono);
        box->setObjectName(QString::fromStdString(Mono3DS::options[id].GetLabel()));
        box->setRange(low, high);
        box->setSuffix(QStringLiteral("%"));
        box->setValue(Mono3DS::options[id].GetValue());
        form->addRow(label, box);
    };
    section(tr("Screen presentation"), tr("Automatic follows the game profile. Overlay keeps the touch screen visible over gameplay."));
    choice(Mono3DS::Mode, tr("Presentation"), {tr("Automatic"), tr("Primary only"), tr("Overlay"), tr("Original dual screen")});
    choice(Mono3DS::Position, tr("Overlay position"), {tr("Adaptive"), tr("Top left"), tr("Top right"), tr("Bottom left"), tr("Bottom right"), tr("Centre")});
    percent(Mono3DS::Size, tr("Overlay height"), 40, 100);
    percent(Mono3DS::Opacity, tr("Overlay opacity"), 20, 100);
    percent(Mono3DS::Scale, tr("Native menu scale"), 70, 130);
    section(tr("Controller and touch"), tr("Toggle the touch screen with L3 by default, or choose Hold. Move the right stick to aim and hold the touch button to drag. Use separate buttons for peek and touch."));
    auto* peek = choice(Mono3DS::Peek, tr("Quick-peek button"), {tr("Off"), tr("Automatic L3"), tr("Select"), tr("L"), tr("R"), tr("Y")});
    choice(Mono3DS::PeekHold, tr("Quick-peek behaviour"), {tr("Toggle"), tr("Hold")});
    choice(Mono3DS::Cursor, tr("Right stick cursor"), {tr("Off"), tr("While peeking"), tr("When touch screen is visible")});
    auto* press = choice(Mono3DS::Press, tr("Touch / drag"), {tr("R"), tr("L"), tr("A"), tr("Y"), tr("Select")});
    section(tr("Experimental enhancements"), tr("Maps require a supported game and Automatic presentation. Move details show base values in supported Pokémon battles."));
    if (title_id == Mono3DS::Oot::Title)
        choice(Mono3DS::MapEnabled, tr("Compact map and items"), {tr("Off"), tr("During play")});
    else
        choice(Mono3DS::MapEnabled, tr("AreaNav minimap"), {tr("Off"), tr("When detected")});
    choice(Mono3DS::MapCorner, tr("Minimap corner"), {tr("Top left"), tr("Top right"), tr("Bottom left"), tr("Bottom right")});
    percent(Mono3DS::MapSize, tr("Minimap width"), 18, 42);
    percent(Mono3DS::MapOpacity, tr("Minimap opacity"), 30, 100);
    choice(Mono3DS::Details, tr("Move details"), {tr("Off"), tr("Base power and accuracy")});
    const auto avoid_conflict = [peek, press] {
        const int conflict[] = {-1, -1, 4, 1, 0, 3};
        if (press->currentIndex() == conflict[peek->currentIndex()])
            press->setCurrentIndex(press->currentIndex() == 0 ? 1 : 0);
    };
    connect(peek, &QComboBox::currentIndexChanged, mono, avoid_conflict);
    connect(press, &QComboBox::currentIndexChanged, mono, avoid_conflict);
    avoid_conflict();
    if (is_powered_on)
        hint->setText(tr("Changes take effect on resume. Use the Layout tab for the original screen layouts."));
    auto* scroll = new QScrollArea(this);
    scroll->setWidgetResizable(true);
    scroll->setWidget(mono);
    ui->tabWidget->addTab(scroll, tr("Mono3DS"));
    connect(ui->tabWidget, &QTabWidget::currentChanged, this, [this, scroll](int) {
        if (ui->tabWidget->currentWidget() == scroll)
            profile_editor->Open(title_id, filename, system.IsPoweredOn());
    });

    if (is_powered_on) {
        auto* note = new QLabel(tr("Restart required for disabled graphics settings, including the graphics API, GPU and asynchronous shaders."), this);
        note->setWordWrap(true);
        ui->verticalLayout_3->insertWidget(0, note);
    }
    setFocusPolicy(Qt::ClickFocus);
    setWindowTitle(tr("Properties"));

    scene = new QGraphicsScene;
    ui->icon_view->setScene(scene);

    if (system.IsPoweredOn()) {
        QPushButton* apply_button = ui->buttonBox->addButton(QDialogButtonBox::Apply);
        connect(apply_button, &QAbstractButton::clicked, this,
                &ConfigurePerGame::HandleApplyButtonClicked);
    }

    connect(ui->button_reset_per_game, &QPushButton::clicked, this,
            &ConfigurePerGame::ResetDefaults);

    connect(ui->buttonBox, &QDialogButtonBox::accepted, this,
            &ConfigurePerGame::HandleAcceptedEvent);

    LoadConfiguration();
}

ConfigurePerGame::~ConfigurePerGame() = default;

void ConfigurePerGame::ResetDefaults() {
    const auto config_file_name = title_id == 0 ? filename : fmt::format("{:016X}", title_id);
    QMessageBox::StandardButton answer = QMessageBox::question(
        this, QStringLiteral("Mono3DS"),
        tr("Are you sure you want to <b>reset your settings for this application</b>?"),
        QMessageBox::Yes | QMessageBox::No, QMessageBox::No);

    if (answer == QMessageBox::No) {
        return;
    }

    FileUtil::Delete(fmt::format("{}/custom/{}.ini",
                                 FileUtil::GetUserPath(FileUtil::UserPath::ConfigDir),
                                 config_file_name));
    close();
}

void ConfigurePerGame::HandleAcceptedEvent() {
    if (!profile_editor->Save())
        return;
    if (ui->tabWidget->currentWidget() == cheat_tab.get()) {
        cheat_tab->ApplyConfiguration();
    }
    accept();
}

void ConfigurePerGame::ShowHandheldPage(bool performance) {
    if (performance)
        ui->tabWidget->setCurrentWidget(enhancements_tab.get());
    else
        ui->tabWidget->setCurrentIndex(ui->tabWidget->count() - 1);
}

void ConfigurePerGame::ApplyConfiguration() {
    general_tab->ApplyConfiguration();
    system_tab->ApplyConfiguration();
    enhancements_tab->ApplyConfiguration();
    layout_tab->ApplyConfiguration();
    graphics_tab->ApplyConfiguration();
    audio_tab->ApplyConfiguration();
    debug_tab->ApplyConfiguration();

    if (!profile_editor->HasProfile()) {
        for (auto& option : Mono3DS::options) {
            const auto name = QString::fromStdString(option.GetLabel());
            auto* combo = findChild<QComboBox*>(name);
            const int value = combo ? combo->currentIndex() : findChild<QSpinBox*>(name)->value();
            option.SetGlobal(false);
            option.SetValue(value);
        }
    }
    system.ApplySettings();
    Settings::LogSettings();
    game_config->Save();
}

void ConfigurePerGame::changeEvent(QEvent* event) {
    if (event->type() == QEvent::LanguageChange) {
        RetranslateUI();
    }

    QDialog::changeEvent(event);
}

void ConfigurePerGame::RetranslateUI() {
    ui->retranslateUi(this);
}

void ConfigurePerGame::HandleApplyButtonClicked() {
    if (!profile_editor->Save())
        return;
    ApplyConfiguration();
    if (ui->tabWidget->currentWidget() == cheat_tab.get()) {
        cheat_tab->ApplyConfiguration();
    }
}

void ConfigurePerGame::LoadConfiguration() {
    if (filename.empty()) {
        return;
    }

    ui->display_title_id->setText(
        QStringLiteral("%1").arg(title_id, 16, 16, QLatin1Char{'0'}).toUpper());

    std::unique_ptr<Loader::AppLoader> loader_ptr;
    Loader::AppLoader* loader;
    if (system.IsPoweredOn()) {
        loader = &system.GetAppLoader();
    } else {
        loader_ptr = Loader::GetLoader(filename);
        loader = loader_ptr.get();
    }

    std::string title;
    if (loader->ReadTitle(title, false) == Loader::ResultStatus::Success)
        ui->display_name->setText(QString::fromStdString(title));

    std::vector<u8> bytes;
    if (loader->ReadIcon(bytes, false) == Loader::ResultStatus::Success) {
        scene->clear();

        QPixmap map = GetQPixmapFromSMDH(bytes);
        scene->addPixmap(map.scaled(ui->icon_view->width(), ui->icon_view->height(),
                                    Qt::IgnoreAspectRatio, Qt::SmoothTransformation));
    }

    ui->display_filepath->setText(QString::fromStdString(filename));

    ui->display_format->setText(QString::fromStdString(Loader::GetFileTypeString(
        loader->GetFileType(), loader->IsFileCompressed(), loader->IsFileBundle())));

    const auto valueText = ReadableByteSize(FileUtil::GetSize(filename));
    ui->display_size->setText(valueText);
}
