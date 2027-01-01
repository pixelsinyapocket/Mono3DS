// Mono3DS contributors, GPLv3 or later. See LICENSE.txt.
#include <algorithm>
#include <cstdlib>
#include <QPointer>
#include <QAbstractButton>
#include <QAbstractItemView>
#include <QApplication>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDesktopServices>
#include <QFileDialog>
#include <QScreen>
#include <QUrl>
#include <QListWidget>
#include <QFileInfo>
#include <QKeyEvent>
#include <QLabel>
#include <QMenu>
#include <QMessageBox>
#include <QTabWidget>
#include <QVBoxLayout>
#include "citra_qt/bootmanager.h"
#include "citra_qt/citra_qt.h"
#include "citra_qt/configuration/config.h"
#include "citra_qt/game_list.h"
#include "citra_qt/uisettings.h"
#include "core/movie.h"
#include "common/settings.h"
#include "ui_main.h"
#ifdef HAVE_SDL2
#include <SDL.h>
#endif

namespace {
enum Pad : u32 {
    Up = 1, Down = 2, Left = 4, Right = 8, Accept = 16, Back = 32,
    Properties = 64, Continue = 128, SettingsButton = 256, Prev = 512, Next = 1024, Guide = 2048
};

// Borrow the controllers already opened by InputCommon. No new event pump.
u32 ReadNavigation(int& prompts, u32 previous) {
    prompts = 0;
#ifdef HAVE_SDL2
    u32 keys = 0;
    SDL_LockJoysticks();
    for (int i = 0; i < SDL_NumJoysticks(); ++i) {
        auto* pad = SDL_GameControllerFromInstanceID(SDL_JoystickGetDeviceInstanceID(i));
        if (!pad)
            continue;
        const auto type = SDL_GameControllerGetType(pad);
        prompts = type == SDL_CONTROLLER_TYPE_XBOXONE || type == SDL_CONTROLLER_TYPE_XBOX360 ? 2 : 1;
        constexpr SDL_GameControllerButton buttons[] = {
            SDL_CONTROLLER_BUTTON_DPAD_UP, SDL_CONTROLLER_BUTTON_DPAD_DOWN,
            SDL_CONTROLLER_BUTTON_DPAD_LEFT, SDL_CONTROLLER_BUTTON_DPAD_RIGHT,
            SDL_CONTROLLER_BUTTON_A, SDL_CONTROLLER_BUTTON_B, SDL_CONTROLLER_BUTTON_X,
            SDL_CONTROLLER_BUTTON_Y, SDL_CONTROLLER_BUTTON_START,
            SDL_CONTROLLER_BUTTON_LEFTSHOULDER, SDL_CONTROLLER_BUTTON_RIGHTSHOULDER,
            SDL_CONTROLLER_BUTTON_BACK};
        for (unsigned j = 0; j < std::size(buttons); ++j)
            if (SDL_GameControllerGetButton(pad, buttons[j]))
                keys |= 1u << j;
        const int x = SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_LEFTX);
        const int y = SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_LEFTY);
        const int threshold = previous & 15 ? 10500 : 17500;
        if (!(keys & 15) && std::max(std::abs(x), std::abs(y)) > threshold)
            keys |= std::abs(x) > std::abs(y) ? (x > 0 ? Right : Left) : (y > 0 ? Down : Up);
        if (keys)
            break;
    }
    SDL_UnlockJoysticks();
    return keys;
#else
    return 0;
#endif
}

void SendKey(QWidget* target, int key) {
    QPointer<QWidget> safe = target;
    QKeyEvent press(QEvent::KeyPress, key, Qt::NoModifier);
    QApplication::sendEvent(target, &press);
    if (safe) {
        QKeyEvent release(QEvent::KeyRelease, key, Qt::NoModifier);
        QApplication::sendEvent(safe.data(), &release);
    }
}
QString ControllerStatus(int type) {
    return type > 0 ? QObject::tr("Controller connected. Check custom bindings in Settings → Controls.")
                    : QObject::tr("No controller detected. Connect a gamepad or use the keyboard and mouse.");
}

void StylePanel(QDialog& panel) {
    panel.setObjectName(QStringLiteral("quick"));
    panel.setStyleSheet(QStringLiteral(
        "QDialog#quick {background:#0c1421;}"
        "#quick QLabel {color:#eaf4ff;}"
        "#quick QPushButton {background:#19273a;color:#eef6ff;border:2px solid #27384c;"
        "border-radius:9px;padding:6px 14px;text-align:left;}"
        "#quick QPushButton:hover {background:#233d51;}"
        "#quick QPushButton:focus {background:#164447;border-color:#63e6cc;}"
        "#quick QPushButton:pressed {background:#205752;}"
        "#quick QPushButton:disabled {color:#8599ae;}"));
}
} // namespace

void GMainWindow::ShowHandheldGuide(bool onboarding) {
    if (guide_controller || emulation_running)
        return;
    QDialog guide(this);
    guide.setWindowTitle(tr("Mono3DS · Getting started"));
    StylePanel(guide);
    auto* column = new QVBoxLayout(&guide);
    column->setContentsMargins(18, 14, 18, 14);
    const auto line = [&](const QString& text) {
        auto* label = new QLabel(text, &guide);
        label->setWordWrap(true);
        label->setTextFormat(Qt::PlainText);
        column->addWidget(label);
        return label;
    };
    line(tr("Mono3DS  ·  %1").arg(QCoreApplication::applicationVersion()))
        ->setStyleSheet(QStringLiteral("font-size:14pt;font-weight:600;"));
    line(tr("By Pixels inya pocket"));
    line(tr("Choose a folder containing your game dumps. Keep the portable user folder writable "
            "for settings and saves. A short path such as C:\\Mono3DS works best."));
    line(tr("Automatic layout keeps gameplay on one screen when possible. Both screens stay "
            "available when a game needs them. Change this in Properties → Mono3DS."));
    guide_controller = line(ControllerStatus(prompt_type));
    line(tr("Library   ·   D-pad or stick to browse, A to play, X for properties, Y to continue, "
            "Start for settings and Select for this guide."));
    line(tr("Folder picker   ·   LB and RB move between controls. Press Start to choose the folder."));
    line(tr("In game   ·   R3 or F12 opens the quick menu. Press L3 to toggle quick-peek, aim with the "
            "right stick and hold 3DS R to drag. F9 switches screens."));
    auto* choose = new QPushButton(tr("Choose game folder"), &guide);
    column->addWidget(choose);
    auto* done = new QPushButton(onboarding ? tr("Skip setup") : tr("Back to library"), &guide);
    column->addWidget(done);
    connect(choose, &QPushButton::clicked, &guide, &QDialog::accept);
    connect(done, &QPushButton::clicked, &guide, &QDialog::reject);
    (onboarding ? choose : done)->setFocus();
    guide.resize(std::min(520, screen()->availableGeometry().width() - 32), guide.sizeHint().height());
    const bool add = guide.exec() == QDialog::Accepted;
    guide_controller = nullptr;
    if (add)
        OnGameListAddDirectory();
}

void GMainWindow::InitializeHandheld() {
    auto* guide = ui->menu_Help->addAction(tr("Getting started and shortcuts"));
    connect(guide, &QAction::triggered, this, [this] { ShowHandheldGuide(false); });
    connect(ui->menu_Help, &QMenu::aboutToShow, this, [this, guide] {
        guide->setEnabled(!emulation_running);
    });
    ui->menu_Help->addAction(tr("Mono3DS on GitHub"), [] {
        QDesktopServices::openUrl(QUrl(QStringLiteral("https://github.com/pixelsinyapocket/Mono3DS")));
    });
    performance_hud = new QLabel(this, Qt::ToolTip | Qt::FramelessWindowHint |
                                          Qt::WindowTransparentForInput | Qt::WindowDoesNotAcceptFocus);
    performance_hud->setAttribute(Qt::WA_ShowWithoutActivating);
    performance_hud->setStyleSheet(QStringLiteral(
        "background:#152437;color:white;padding:5px 10px;border-radius:6px;font-weight:600;"));
    quick_menu_action = ui->menu_Emulation->addAction(tr("Quick Menu"));
    quick_menu_action->setEnabled(false);
    connect(quick_menu_action, &QAction::triggered, this, &GMainWindow::ShowQuickMenu,
            Qt::QueuedConnection);
    continue_action = new QAction(tr("Continue Playing"), this);
    ui->menu_File->insertAction(ui->action_Load_File, continue_action);
    continue_action->setEnabled(!UISettings::values.last_played.isEmpty());
    connect(continue_action, &QAction::triggered, this, &GMainWindow::ContinuePlaying);

    auto* bar = new QWidget(game_list);
    auto* row = new QHBoxLayout(bar);
    bar->setObjectName(QStringLiteral("libraryHeader"));
    bar->setAttribute(Qt::WA_StyledBackground);
    bar->setStyleSheet(QStringLiteral(
        "#libraryHeader{background:#0c1421;}"
        "#libraryHeader QLabel{color:#adc2d5;}"
        "#libraryHeader QPushButton{padding:8px 14px;border:2px solid #27384c;"
        "border-radius:8px;background:#19273a;color:#f4f8ff;font-weight:600;}"
        "#libraryHeader QPushButton:hover,#libraryHeader QPushButton:focus{background:#164447;border-color:#63e6cc;}"
        "#libraryHeader QPushButton:disabled{color:#8398ab;}"));
    row->setContentsMargins(16, 12, 16, 12);
    row->setSpacing(8);
    auto* brand = new QLabel(QStringLiteral("Mono3DS"),bar);
    brand->setStyleSheet(QStringLiteral("QLabel {color:#63e6cc;font-size:20px;font-weight:700;padding-right:12px;}"));
    row->addWidget(brand);
    auto* play = new QPushButton(continue_action->text(), bar);
    play->setStyleSheet(QStringLiteral(
        "QPushButton:enabled {background:#63e6cc;color:#0c1421;border-color:#63e6cc;}"
        "QPushButton:enabled:hover,QPushButton:enabled:focus {background:#b3fff0;border-color:white;}"));
    play->setEnabled(continue_action->isEnabled());
    connect(continue_action, &QAction::changed, play, [this, play] {
        play->setEnabled(continue_action->isEnabled());
    });
    connect(play, &QPushButton::clicked, continue_action, &QAction::trigger);
    row->addWidget(play);
    play->setToolTip(tr("Start the last game normally. Use its in-game save to continue."));
    auto* properties = new QPushButton(tr("Properties"), bar);
    connect(properties, &QPushButton::clicked, this, [this] { game_list->Navigate(Qt::Key_X); });
    row->addWidget(properties);
    auto* settings = new QPushButton(tr("Settings"), bar);
    connect(settings, &QPushButton::clicked, this, &GMainWindow::OnConfigure);
    row->addWidget(settings);
    auto* shortcuts = new QPushButton(tr("Shortcuts"), bar);
    connect(shortcuts, &QPushButton::clicked, this, [this] { ShowHandheldGuide(false); });
    row->addWidget(shortcuts);
    library_prompt = new QLabel(bar);
    library_prompt->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    library_prompt->setWordWrap(true);
    library_prompt->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    row->addWidget(library_prompt, 1);
    static_cast<QVBoxLayout*>(game_list->QWidget::layout())->insertWidget(0, bar);
    hotkey_registry.buttonMonitor.route_frontend = [this] { return RouteController(); };
}

void GMainWindow::ContinuePlaying() {
    if (emulation_running)
        return;
    const auto file = UISettings::values.last_played;
    if (!QFileInfo(file).isFile()) {
        QMessageBox::information(this, tr("Continue Playing"),
            tr("The last game is unavailable. Reconnect its drive or open the game from its new location."));
        return;
    }
    BootGame(file);
}

bool GMainWindow::RouteController() {
    QWidget* modal = QApplication::activeModalWidget();
    if (modal && modal->property("monoDS").toBool())
        return true;
    if (QApplication::applicationState() != Qt::ApplicationActive)
        return true;
    if (emulation_running && !quick_open && !resume_pending && !pending_state_action && !modal)
        return false;
    int prompts;
    const u32 keys = ReadNavigation(prompts, last_ui_keys);
    u32 edge = keys & ~last_ui_keys;
    last_ui_keys = keys;
    if (prompts != prompt_type) {
        prompt_type = prompts;
        if (guide_controller)
            guide_controller->setText(ControllerStatus(prompts));
        library_prompt->setToolTip(ControllerStatus(prompts));
        library_prompt->setText(prompts == 2 ? tr("A  Play    X  Properties    Y  Continue    Start  Settings")
            : prompts ? tr("Stick / D-pad   •   Confirm to play   •   Menu for settings")
                      : tr("Enter to play   •   Right-click for properties"));
    }
    if (resume_pending || pending_state_action) {
        if (!keys && !modal && !quick_open) {
            if (pending_state_action) {
                auto* action = pending_state_action;
                pending_state_action = nullptr;
                action->trigger();
            }
            if (resume_pending && emulation_running && emu_thread)
                OnResumeGame(false);
            resume_pending = false;
        }
        return true;
    }
    if (QWidget::keyboardGrabber() || (!modal && QApplication::activePopupWidget()))
        return true;
    if (edge & 15)
        repeat_ticks = 22;
    else if ((keys & 15) && --repeat_ticks <= 0) {
        edge |= keys & 15;
        repeat_ticks = 7;
    }
    if (!edge)
        return modal || quick_open || keys != 0;
    const int key = edge & Accept ? Qt::Key_Return : edge & Back ? Qt::Key_Escape :
                    edge & Up ? Qt::Key_Up : edge & Down ? Qt::Key_Down :
                    edge & Left ? Qt::Key_Left : edge & Right ? Qt::Key_Right : 0;
    if (!modal && !emulation_running) {
        if (edge & Guide)
            QTimer::singleShot(0, this, [this] { ShowHandheldGuide(false); });
        else if ((edge & Accept) && game_list_placeholder->isVisible())
            QTimer::singleShot(0, this, &GMainWindow::OnGameListAddDirectory);
        else if (edge & SettingsButton)
            QTimer::singleShot(0, this, &GMainWindow::OnConfigure);
        else if (edge & Continue)
            QTimer::singleShot(0, continue_action, &QAction::trigger);
        else if (game_list->isVisible() && (key || (edge & Properties)))
            QTimer::singleShot(0, this, [this, key, edge] {
                if (!emulation_running && !QApplication::activeModalWidget())
                    game_list->Navigate(edge & Properties ? Qt::Key_X : key);
            });
        return true;
    }
    if (!modal)
        return true;
    // Queue dispatch so a nested modal never invalidates the hotkey iteration.
    QTimer::singleShot(0, modal, [modal, key, edge] {
        if (modal != QApplication::activeModalWidget())
            return;
        auto* focus = QApplication::focusWidget();
        if (!focus)
            focus = modal;
        if (auto* popup = QApplication::activePopupWidget()) {
            if (key)
                SendKey(popup->focusWidget() ? popup->focusWidget() : popup, key);
            return;
        }
        if (qobject_cast<QFileDialog*>(modal)) {
            if (edge & SettingsButton) {
                if (auto* box = modal->findChild<QDialogButtonBox*>())
                    for (auto* button : box->buttons())
                        if (box->buttonRole(button) == QDialogButtonBox::AcceptRole && button->isEnabled()) {
                            button->click();
                            return;
                        }
            } else if (edge & (Prev | Next)) {
                SendKey(focus, edge & Prev ? Qt::Key_Backtab : Qt::Key_Tab);
            } else if (key == Qt::Key_Escape) {
                SendKey(modal, key);
            } else if (key) {
                SendKey(focus, key);
            }
            return;
        }
        if (edge & SettingsButton) {
            if (auto* box = modal->findChild<QDialogButtonBox*>()) {
                if (auto* ok = box->button(QDialogButtonBox::Ok); ok && ok->isEnabled())
                    ok->click();
            }
        } else if (edge & (Prev | Next)) {
            if (auto* tabs = modal->findChild<QTabWidget*>(); tabs && tabs->count()) {
                const int n = tabs->count();
                tabs->setCurrentIndex((tabs->currentIndex() + n + (edge & Prev ? -1 : 1)) % n);
            }
        } else if (key == Qt::Key_Return) {
            if (auto* button = qobject_cast<QAbstractButton*>(focus))
                button->click();
            else if (auto* combo = qobject_cast<QComboBox*>(focus))
                combo->showPopup();
            else
                SendKey(focus, key);
        } else if (key == Qt::Key_Escape) {
            SendKey(modal, key);
        } else if (key && qobject_cast<QListWidget*>(focus) &&
                   (key == Qt::Key_Left || key == Qt::Key_Right)) {
            SendKey(focus, key == Qt::Key_Left ? Qt::Key_Up : Qt::Key_Down);
        } else if (key && (qobject_cast<QAbstractButton*>(focus) ||
                           (key == Qt::Key_Up || key == Qt::Key_Down))) {
            SendKey(focus, key == Qt::Key_Up || key == Qt::Key_Left ? Qt::Key_Backtab : Qt::Key_Tab);
        } else if (key) {
            if (auto* combo = qobject_cast<QComboBox*>(focus))
                SendKey(combo, key == Qt::Key_Left ? Qt::Key_Up : Qt::Key_Down);
            else
                SendKey(focus, key);
        }
    });
    return true;
}

void GMainWindow::ShowQuickMenu() {
    if (!emulation_running || !emu_thread || quick_open || resume_pending ||
        QApplication::activeModalWidget() || !system.IsPoweredOn())
        return;
    quick_open = true;
    last_ui_keys = ReadNavigation(prompt_type, last_ui_keys);
    const bool running = emu_thread->IsRunning() && !system.frame_limiter.IsFrameAdvancing();
    if (running)
        OnPauseGame();
    performance_hud->hide();

    enum Action { Resume, Save, Load, LayoutPage, Performance, Controls, Hud, Exit };
    QDialog menu(render_window);
    menu.setWindowTitle(tr("Mono3DS"));
    menu.setWindowModality(Qt::ApplicationModal);
    StylePanel(menu);
    auto* column = new QVBoxLayout(&menu);
    column->setContentsMargins(16, 14, 16, 14);
    auto* heading = new QLabel(tr("Mono3DS   /   Quick menu"), &menu);
    heading->setStyleSheet(QStringLiteral("font-weight:600;font-size:13pt;padding:4px;"));
    column->addWidget(heading);
    const auto add = [&](Action action, const QString& text) {
        auto* button = new QPushButton(text, &menu);
        button->setMinimumWidth(300);
        button->setAutoDefault(true);
        column->addWidget(button);
        connect(button, &QPushButton::clicked, &menu, [&menu, action] { menu.done(int(action)); });
        return button;
    };
    auto* first = add(Resume, tr("Resume game"));
    first->setDefault(true);
    add(Save, tr("Save state   ·   Quick slot"));
    add(Load, tr("Load state   ·   Quick slot"));
    add(LayoutPage, tr("Screen layout and overlays"));
    add(Performance, tr("Performance and graphics"));
    add(Controls, tr("Controller settings"));
    auto* hud = add(Hud, {});
    add(Exit, tr("Exit to game library"));
    auto* help = new QLabel(prompt_type == 2 ? tr("A  Select     B  Back     LB / RB  Settings tabs")
                                            : tr("Confirm to select   ·   Back to resume"), &menu);
    column->addWidget(help);
    first->setFocus();
    while (emulation_running) {
        hud->setText(UISettings::values.performance_hud ? tr("Performance HUD   ·   On")
                                                       : tr("Performance HUD   ·   Off"));
        const int action = menu.exec();
        if (!emulation_running || action == Resume)
            break;
        if (action == Exit) {
            if (QMessageBox::question(render_window, tr("Exit to game library"),
                    tr("Exit this game? Unsaved progress will be lost."),
                    QMessageBox::Yes | QMessageBox::No, QMessageBox::No) == QMessageBox::Yes) {
                OnStopGame();
                break;
            }
        } else if (action == Save || action == Load) {
            const bool save = action == Save;
            if (!save) {
                const auto info = Core::GetSaveStateInfo(game_title_id, movie.GetCurrentMovieID(), 0);
                if (info.slot != 0 || info.status != Core::SaveStateInfo::ValidationStatus::OK) {
                    QMessageBox::information(render_window, tr("Load state"),
                        tr("There is no compatible quick state for this game and build. "
                           "Resume from your in-game save, or use the build that created the state."));
                    continue;
                }
            }
            const auto question = save ? tr("Save to the quick slot? This replaces any existing quick state.")
                                       : tr("Load the quick state? Current unsaved progress will be lost.");
            if (QMessageBox::question(render_window, tr("Save states"), question,
                    QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
                continue;
            UpdateSaveStates();
            pending_state_action = save ? actions_save_state[0] : actions_load_state[0];
            break;
        } else if (action == LayoutPage || action == Performance) {
            requested_page = action == LayoutPage ? GamePage::Layout : GamePage::Performance;
            auto& layout = Settings::values.layout_option;
            const auto before = layout.GetValue();
            const bool global = layout.UsingGlobal();
            OnConfigurePerGame();
            // Opening per-game properties re-reads the on-disk layout. Preserve a
            // temporary layout unless the user explicitly selected another one.
            if (layout.UsingGlobal() && !global) {
                layout.SetGlobal(false);
                layout = before;
            }
            render_window->OnFramebufferSizeChanged();
            requested_page = GamePage::Default;
        } else if (action == Controls) {
            controls_requested = true;
            OnConfigure();
            controls_requested = false;
        } else if (action == Hud) {
            UISettings::values.performance_hud = !UISettings::values.performance_hud;
            config->Save();
        }
    }
    quick_open = false;
    // Drain the button that dismissed the dialog before the next guest HID sample.
    resume_pending = running && emulation_running;
    if (emulation_running)
        render_window->setFocus();
}
