// Pixels inya pocket | GPL-3.0-or-later
#pragma once
#include <QApplication>
#include <QDialog>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QLibrary>
#include <QMenu>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QSaveFile>
#include <QSet>
#include <QTimer>
#include "common/file_util.h"
#include "common/mono_ds.h"
#ifdef HAVE_SDL2
#include <SDL.h>
#endif
namespace MonoDS {
class Player final : public QDialog {
    QLibrary core{QCoreApplication::applicationDirPath() +
                  QStringLiteral("/melondsds_libretro.dll")};
    QFile rom;
    Session s;
    QTimer timer;
    QElapsedTimer clock;
    double next{};
    QString save;
    QByteArray last;
    QSet<int> held;
    int frames{}, padLast{}, cursor{};
    bool mouse{}, paused{};
    QRect bottom;
    QRect items[5];
#ifdef HAVE_SDL2
    SDL_AudioDeviceID audio{};
#endif
    void flush() {
        if (!s.loaded || last.isEmpty())
            return;
        auto* p = static_cast<const char*>(s.get_memory_data(0));
        if (!p || s.get_memory_size(0) != size_t(last.size()) ||
            !memcmp(p, last.constData(), last.size()))
            return;
        QSaveFile f(save);
        if (f.open(QIODevice::WriteOnly) && f.write(p, last.size()) == last.size() && f.commit())
            last = QByteArray(p, last.size());
        else {
            timer.stop();
            QMessageBox::critical(this, tr("DS save failed"), save);
            timer.start();
        }
    }
    void options() {
        if (paused)
            return;
        paused = true;
        timer.stop();
        held.clear();
        mouse = s.down = false;
        QMenu m(this);
        m.setStyleSheet(QStringLiteral(
            "QMenu{background:#0c1421;color:#eff6ff;padding:10px;font-size:16px;border:1px solid #334861;}"
            "QMenu::item{padding:9px 28px;border-radius:6px;}"
            "QMenu::item:selected{background:#164447;color:#63e6cc;}"
            "QMenu::separator{height:1px;background:#334861;margin:6px;}"
            "QMenu::item:disabled{color:#a9bdd0;font-size:13px;}"));
        auto resume = m.addAction(tr("Resume"));
        m.addSeparator();
        m.addAction(tr("SCREEN LAYOUT"))->setEnabled(false);
        auto a = m.addAction(tr("Automatic"));
        auto b = m.addAction(tr("Both screens"));
        auto c = m.addAction(tr("Touchscreen only"));
        auto d = m.addAction(tr("Top screen only"));
        for (auto* item : {a,b,c,d})
            item->setCheckable(true);
        (s.automatic ? a : fixed == Session::Touch ? c : fixed == Session::Top ? d : b)->setChecked(true);
        m.addSeparator();
        auto e = m.addAction(isFullScreen() ? tr("Leave fullscreen") : tr("Fullscreen"));
        m.addSeparator();
        auto q = m.addAction(tr("Return to library"));
        m.setActiveAction(resume);
        const auto size = m.sizeHint();
        auto r = m.exec(mapToGlobal(rect().center() - QPoint(size.width()/2, size.height()/2)));
        if (r == q && QMessageBox::question(this, tr("Return to library?"),
            tr("Progress since your last in-game save will be lost."), QMessageBox::Yes | QMessageBox::No,
            QMessageBox::No) == QMessageBox::Yes) {
            accept();
            return;
        }
        if (r == e)
            isFullScreen() ? showNormal() : showFullScreen();
        if (r == a || r == b || r == c || r == d) {
            s.manual = false;
            s.automatic = r == a;
            fixed = r == c ? Session::Touch : r == d ? Session::Top : Session::Both;
        }
        paused = false;
        timer.start();
    }
    Session::Layout fixed = Session::Both;
    void keyPressEvent(QKeyEvent* e) override {
        if (e->isAutoRepeat())
            return;
        if (e->key() == Qt::Key_Tab) {
            s.manual = !s.manual;
            mouse = false;
        } else if (e->key() == Qt::Key_Escape || e->key() == Qt::Key_F1)
            options();
        else if (e->key() == Qt::Key_F11)
            isFullScreen() ? showNormal() : showFullScreen();
        else
            held.insert(e->key());
    }
    void keyReleaseEvent(QKeyEvent* e) override {
        if (!e->isAutoRepeat())
            held.remove(e->key());
    }
    void point(QPoint p) {
        s.x = std::clamp((p.x() - bottom.left()) * 256 / bottom.width(), 0, 255);
        s.y = std::clamp((p.y() - bottom.top()) * 192 / bottom.height(), 0, 191);
    }
    void mousePressEvent(QMouseEvent* e) override {
        if (e->button() == Qt::RightButton) {
            options();
            return;
        }
        for (int i = 0; i < s.commands(); ++i)
            if (items[i].contains(e->pos())) {
                s.command(i);
                return;
            }
        for (int i = 0; i < s.choices(); i++)
            if (items[i].contains(e->pos())) {
                s.choose(i);
                return;
            }
        if (bottom.contains(e->pos())) {
            point(e->pos());
            mouse = true;
            s.pulse = std::max(2, s.pulse);
        }
    }
    void mouseMoveEvent(QMouseEvent* e) override {
        if (mouse && !bottom.isEmpty())
            point(e->pos());
    }
    void mouseReleaseEvent(QMouseEvent*) override {
        mouse = false;
    }
    void drawCommands(QPainter& p, const QRect& top, int count) {
        // Use only the original command prompt band. HP and both sprites
        // stay at their original scale, including when a turn starts.
        const int h = top.height() / 4;
        const QRect band(top.left(), top.bottom() - h + 1, top.width(), h);
        const int gap = std::max(2, h / 16);
        const int w = (band.width() - gap * (count + 1)) / count;
        p.setRenderHint(QPainter::Antialiasing);
        p.fillRect(band, QColor(29, 43, 57));
        QFont f = font();
        f.setPixelSize(h / 4);
        f.setBold(true);
        p.setFont(f);
        constexpr QRgb colors[]{0xffbb3546, 0xff995708, 0xff187052, 0xff28639b};
        const QString labels[]{tr("Fight"), tr("Bag"), tr("Pokémon"), tr("Run")};
        for (int i = 0; i < count; ++i) {
            const bool sel = s.selected == i;
            const QRect box(band.left() + gap + i * (w + gap), band.top() + gap, w, h - 2 * gap);
            items[i] = box;
            const QColor base(colors[i]);
            QLinearGradient shade(box.topLeft(), box.bottomLeft());
            shade.setColorAt(0, base.lighter(120));
            shade.setColorAt(1, base);
            p.setBrush(QBrush(shade));
            p.setPen(QPen(sel ? QColor(255, 245, 158) : base.darker(140),
                          sel ? std::max(2, h / 21) : 1));
            p.drawRoundedRect(box, h / 8, h / 8);
            p.setPen(Qt::white);
            p.drawText(box, Qt::AlignCenter, labels[i]);
        }
    }
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.fillRect(rect(), QColor(13, 20, 30));
        QImage image(reinterpret_cast<uchar*>(s.frame.data()), 256, 384, QImage::Format_RGB32);
        auto mode = s.manual || s.automatic ? s.display() : fixed;
        auto fit = [](QRect box) {
            QSize size = QSize(256, 192).scaled(box.size(), Qt::KeepAspectRatio);
            QRect target(QPoint(), size);
            target.moveCenter(box.center());
            return target;
        };
        QRect top = fit(rect());
        bottom = {};
        if (mode == Session::Keyboard) {
            bottom = fit({0, height() / 5, width(), height() * 4 / 5});
            top = QRect(bottom.x(), bottom.y() - bottom.height() / 4, bottom.width(),
                        bottom.height() / 4);
        } else if (mode == Session::Both) {
            if (width() * 3 > height() * 4) {
                top = fit({0, 0, width() / 2, height()});
                bottom = top.translated(width() / 2, 0);
            } else {
                top = fit({0, 0, width(), height() / 2});
                bottom = top.translated(0, height() / 2);
            }
        } else if (mode == Session::Touch)
            bottom = top;
        else if (mode == Session::OriginalOverlay) {
            bottom = fit({0, 0, width() * 78 / 100, height() * 78 / 100});
            bottom.moveCenter(rect().center());
        } else if (mode == Session::Inset) {
            bottom = fit({0, 0, width() * 56 / 100, height() * 56 / 100});
            bottom.moveBottomRight(rect().bottomRight() - QPoint(8, 8));
        }
        if (mode != Session::Touch)
            p.drawImage(top, image,
                        mode == Session::Keyboard ? QRect(0, 144, 256, 48) : QRect(0, 0, 256, 192));
        if (!bottom.isEmpty()) {
            p.fillRect(bottom.adjusted(-3, -3, 3, 3), QColor(59, 96, 125));
            p.drawImage(bottom, image, QRect(0, 192, 256, 192));
            if (cursor) {
                QPoint pt = bottom.topLeft() +
                            QPoint(s.x * bottom.width() / 256, s.y * bottom.height() / 192);
                p.setPen(QPen(Qt::black, 5));
                p.drawEllipse(pt, 8, 8);
                p.setPen(QPen(Qt::white, 2));
                p.drawEllipse(pt, 8, 8);
            }
        }
        if (const int count = s.commands())
            drawCommands(p, top, count);
        if (int n = s.choices()) {
            p.setRenderHint(QPainter::Antialiasing);
            int h = top.height() / 11, w = top.width() * 42 / 100;
            if (n == 3)
                w = (top.width() - 24) / 3;
            QFont f = font();
            f.setPixelSize(n == 3 ? h / 3 : h * 2 / 5);
            f.setBold(true);
            p.setFont(f);
            QStringList names = n == 2 ? QStringList{tr("Yes"), tr("No")}
                                         : QStringList{tr("Control info"), tr("Adventure info"),
                                                       tr("No info needed")};
            for (int i = 0; i < n; i++) {
                auto& box = items[i];
                box = n == 3 ? QRect(top.left() + 6 + i * (w + 6), top.bottom() - h - 10, w, h)
                             : QRect(top.right() - w - 12,
                                     top.top() + top.height() / 12 + i * (h + 6), w, h);
                const bool sel = i == s.selected;
                p.setPen(QPen(sel ? Qt::white : QColor(89, 114, 136), sel ? 3 : 1));
                p.setBrush(sel ? (s.heart ? QColor(13, 130, 136) : QColor(56, 88, 172))
                               : QColor(235, 241, 246));
                p.drawRoundedRect(box, h / 4, h / 4);
                p.setPen(sel ? Qt::white : QColor(34, 53, 75));
                p.drawText(box, Qt::AlignCenter, names[i]);
            }
        }
    }
    int controls() {
        const int map[] = {Qt::Key_X,  Qt::Key_A,    Qt::Key_Shift, Qt::Key_Return,
                           Qt::Key_Up, Qt::Key_Down, Qt::Key_Left,  Qt::Key_Right,
                           Qt::Key_Z,  Qt::Key_S,    Qt::Key_Q,     Qt::Key_W};
        int mask = 0;
        for (int i = 0; i < 12; i++)
            if (held.contains(map[i]))
                mask |= 1 << i;
        s.down = mouse;
        if (cursor)
            --cursor;
#ifdef HAVE_SDL2
        int pad = 0;
        SDL_LockJoysticks();
        for (int i = 0; i < SDL_NumJoysticks(); i++) {
            auto* g = SDL_GameControllerFromInstanceID(SDL_JoystickGetDeviceInstanceID(i));
            if (!g)
                continue;
            const SDL_GameControllerButton btn[] = {SDL_CONTROLLER_BUTTON_B,
                                                    SDL_CONTROLLER_BUTTON_Y,
                                                    SDL_CONTROLLER_BUTTON_BACK,
                                                    SDL_CONTROLLER_BUTTON_START,
                                                    SDL_CONTROLLER_BUTTON_DPAD_UP,
                                                    SDL_CONTROLLER_BUTTON_DPAD_DOWN,
                                                    SDL_CONTROLLER_BUTTON_DPAD_LEFT,
                                                    SDL_CONTROLLER_BUTTON_DPAD_RIGHT,
                                                    SDL_CONTROLLER_BUTTON_A,
                                                    SDL_CONTROLLER_BUTTON_X,
                                                    SDL_CONTROLLER_BUTTON_LEFTSHOULDER,
                                                    SDL_CONTROLLER_BUTTON_RIGHTSHOULDER,
                                                    SDL_CONTROLLER_BUTTON_LEFTSTICK,
                                                    SDL_CONTROLLER_BUTTON_RIGHTSTICK};
            for (int j = 0; j < 14; j++)
                if (SDL_GameControllerGetButton(g, btn[j]))
                    pad |= 1 << j;
            auto axis = [g](SDL_GameControllerAxis a) {
                return int(SDL_GameControllerGetAxis(g, a));
            };
            int x = axis(SDL_CONTROLLER_AXIS_LEFTX), y = axis(SDL_CONTROLLER_AXIS_LEFTY);
            pad |= (x < -16000 ? 64 : x > 16000 ? 128 : 0) | (y < -16000 ? 16 : y > 16000 ? 32 : 0);
            if (!bottom.isEmpty()) {
                int dx = axis(SDL_CONTROLLER_AXIS_RIGHTX) / 7000,
                    dy = axis(SDL_CONTROLLER_AXIS_RIGHTY) / 7000;
                if (dx || dy) {
                    s.x = std::clamp(s.x + dx, 0, 255);
                    s.y = std::clamp(s.y + dy, 0, 191);
                    cursor = 90;
                }
                if (axis(SDL_CONTROLLER_AXIS_TRIGGERRIGHT) > 16000) {
                    s.down = true;
                    cursor = 90;
                }
            }
            break;
        }
        SDL_UnlockJoysticks();
        int edge = pad & ~padLast;
        padLast = pad;
        if (edge & 4096) {
            s.manual = !s.manual;
            mouse = s.down = false;
        }
        if (edge & 8192)
            QTimer::singleShot(0, this, [this] { options(); });
        mask |= pad & 4095;
#endif
        return mask;
    }
    void step() {
        if (!isActiveWindow()) {
            held.clear();
            mouse = false;
            timer.start(80);
            return;
        }
        const double now = clock.nsecsElapsed() / 1e6;
        if (now > next + 60)
            next = now;
        s.tick(controls());
#ifdef HAVE_SDL2
        if (audio && SDL_GetQueuedAudioSize(audio) < s.av.timing.sample_rate * 0.35)
            SDL_QueueAudio(audio, s.sound.data(), Uint32(s.sound.size() * 2));
#endif
        if (++frames % 120 == 0)
            flush();
        update();
        next += 1000 / s.av.timing.fps;
        timer.start(std::max(0, int(next - clock.nsecsElapsed() / 1e6 + 0.5)));
    }

public:
    explicit Player(QWidget* parent) : QDialog(parent) {
        setProperty("monoDS", true);
        resize(960, 720);
        setWindowFlags(Qt::Window);
        setMinimumSize(320, 240);
        timer.setTimerType(Qt::PreciseTimer);
        timer.setSingleShot(true);
        connect(&timer, &QTimer::timeout, this, [this] { step(); });
    }
    bool started = false;
    void play(const QString& file) {
        setWindowTitle(tr("Mono3DS  |  Nintendo DS  |  %1   Â·   Tab  Touchscreen    Esc  Menu")
                           .arg(QFileInfo(file).baseName()));
        QString root = QString::fromStdString(FileUtil::GetUserPath(FileUtil::UserPath::UserDir)) +
                       QStringLiteral("/nds");
        rom.setFileName(file);
        if (!QDir().mkpath(root) || !rom.open(QIODevice::ReadOnly) || !core.load()) {
            QMessageBox::warning(
                this, tr("Nintendo DS"),
                tr("Check the game, writable user/nds folder and melonDS DS core.\n%1")
                    .arg(core.errorString()));
            return;
        }
        const auto bytes = rom.size();
        auto* ptr = reinterpret_cast<const char*>(rom.map(0, bytes, QFileDevice::MapPrivateOption));
        if (!s.open([this](const char* n) { return core.resolve(n); }, root.toStdString(),
                    file.toStdString(), ptr, bytes)) {
            QMessageBox::warning(this, tr("DS game could not start"),
                                 QString::fromStdString(s.error) + QStringLiteral("\n") + file);
            return;
        }
        save = root + QStringLiteral("/") + QFileInfo(file).completeBaseName() +
               QStringLiteral(".sav");
        if (auto* ram = static_cast<char*>(s.get_memory_data(0))) {
            // Release the reader before exec() so QSaveFile can replace an
            // existing save on Windows while the session is still running.
            QFile old(save);
            auto size = qsizetype(s.get_memory_size(0));
            last = QByteArray(ram, size);
            if (old.exists()) {
                if (!old.open(QIODevice::ReadOnly) || old.size() != size ||
                    (last = old.readAll()).size() != size) {
                    QMessageBox::critical(this, tr("Cannot safely load DS save"), save);
                    return;
                }
                memcpy(ram, last.constData(), size);
            }
        }
#ifdef HAVE_SDL2
        if (SDL_InitSubSystem(SDL_INIT_AUDIO) == 0) {
            SDL_AudioSpec spec{};
            spec.freq = int(s.av.timing.sample_rate + 0.5);
            spec.format = AUDIO_S16SYS;
            spec.channels = 2;
            spec.samples = 1024;
            audio = SDL_OpenAudioDevice(nullptr, 0, &spec, nullptr, 0);
            if (audio)
                SDL_PauseAudioDevice(audio, 0);
        }
#endif
        started = true;
        clock.start();
        s.supports_bar = true;
        timer.start(0);
        exec();
        timer.stop();
        flush();
        if (qEnvironmentVariableIsSet("MONO_DS_TRACE")) {
            QSaveFile out(save + QStringLiteral(".states.tsv"));
            if (out.open(QIODevice::WriteOnly)) {
                out.write("frame\tbottom_signature\tlayout\tchoices\twait\n");
                for (auto j = s.sequence > 128 ? s.sequence - 128 : 0u; j < s.sequence; j++) {
                    const auto& t = s.changes[j % 128];
                    out.write(QByteArray::number(t.tick) + '\t' + QByteArray::number(t.lower, 16) +
                              '\t' + QByteArray::number(int(t.view)) + '\t' +
                              QByteArray::number(t.choices) + '\t' + MonoInput::Name(t.wait) + '\n');
                }
                out.commit();
            }
        }
#ifdef HAVE_SDL2
        if (audio)
            SDL_CloseAudioDevice(audio);
        SDL_QuitSubSystem(SDL_INIT_AUDIO);
#endif
    }
};
} // namespace MonoDS
