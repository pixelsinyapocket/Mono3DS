// Mono3DS contributors, GPLv3 or later. See LICENSE.txt.
#include <QComboBox>
#include <QDir>
#include <QFileDialog>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QSaveFile>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QStandardItemModel>
#include <QVBoxLayout>
#include "citra_qt/configuration/mono_profile_editor.h"
#include "core/frontend/mono_capture.h"
#include "core/frontend/mono_oot.h"
#include "core/frontend/mono_profile.h"
#include "core/hle/service/am/am.h"
#include "core/loader/ncch.h"

namespace {
using namespace Mono3DS;
QString Key(int index) {
    return QString::fromStdString(options[index].GetLabel());
}
QString Official(BuildId id) {
    if (MatchesSun(id.title, id.revision, id.text))
        return QStringLiteral("Official \u00b7 Pok\u00e9mon Sun \u00b7 Experimental");
    if (id.title == Oot::Title && id.text == Oot::Fingerprint && id.revision == 0)
        return QStringLiteral("Official · Ocarina of Time 3D · Experimental");
    if (const auto* p = FindProfile(id.title); p && p->text_id == id.text) {
        if (id.title == pokemon_y.title && id.revision == 0)
            return QStringLiteral("Official · Pokémon Y · Playtested on earlier builds");
        if (id.title == alpha_sapphire.title && id.revision == 3)
            return QStringLiteral("Official · Pokémon Alpha Sapphire · Experimental");
    }
    return QStringLiteral("Official · Universal fallback");
}
} // namespace

MonoProfileEditor::MonoProfileEditor(QWidget* parent) : QWidget(parent), pane(parent) {
    auto* column = new QVBoxLayout(this);
    column->setContentsMargins(0, 0, 0, 0);
    status = new QLabel(this);
    status->setTextFormat(Qt::PlainText);
    status->setTextInteractionFlags(Qt::TextSelectableByMouse);
    status->setWordWrap(true);
    column->addWidget(status);
    tools = new QWidget(this);
    auto* buttons = new QHBoxLayout(tools);
    buttons->setContentsMargins(0, 0, 0, 0);
    const auto button = [&](const QString& label, auto fn) {
        auto* b = new QPushButton(label, tools);
        b->setAutoDefault(false);
        buttons->addWidget(b);
        connect(b, &QPushButton::clicked, this, fn);
    };
    button(tr("New custom"), [this] {
        Mono3DS::PresentationProfile p;
        ReadControls(p);
        p.name = "My layout";
        p.author = "Local";
        p.version = "1";
        p.builds = {build};
        profile = p;
        restore = false;
        ShowProfile();
        name->setFocus();
        name->selectAll();
    });
    button(tr("Import…"), &MonoProfileEditor::Import);
    button(tr("Export…"), &MonoProfileEditor::Export);
    button(tr("Official defaults"), [this] {
        if (QMessageBox::question(this, tr("Restore Mono3DS defaults?"),
                tr("Reset this game's presentation and shortcuts? OK or Apply will remove "
                   "the saved profile override. Your game saves will stay intact."),
                QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
            return;
        profile.reset();
        restore = true;
        ShowProfile();
    });
    column->addWidget(tools);
    fields = new QWidget(this);
    auto* rows = new QFormLayout(fields);
    rows->setContentsMargins(0, 0, 0, 0);
    name = new QLineEdit(fields);
    author = new QLineEdit(fields);
    version = new QLineEdit(fields);
    for (auto* input : {name, author, version}) {
        input->setMaxLength(64);
        connect(input, &QLineEdit::textEdited, this, [this] { Describe(); });
    }
    rows->addRow(tr("Name"), name);
    rows->addRow(tr("Author"), author);
    rows->addRow(tr("Version"), version);
    auto* region = new QHBoxLayout;
    const QString labels[]{tr("X "), tr("Y "), tr("W "), tr("H ")};
    for (int i = 0; i < 4; ++i) {
        crop[i] = new QSpinBox(fields);
        crop[i]->setPrefix(labels[i]);
        crop[i]->setRange(i < 2 ? 0 : 8, (i % 2 ? 240 : 320) - (i < 2 ? 8 : 0));
        region->addWidget(crop[i]);
        connect(crop[i], &QSpinBox::valueChanged, this, [this] { Describe(); });
    }
    rows->addRow(tr("Overlay crop"), region);
    auto* help =
        new QLabel(tr("Crop uses 320 × 240 touch coordinates in Overlay mode. "
                      "Quick-peek shows the whole screen. OK or Apply saves this profile."),
                   fields);
    help->setWordWrap(true);
    rows->addRow(help);
    column->addWidget(fields);
    fields->hide();
}

QString MonoProfileEditor::LocalPath() const {
    return QString::fromStdString(Mono3DS::ProfilePath(build.title));
}

void MonoProfileEditor::Open(u64 title, const std::string& filename, bool live) {
    if (opened)
        return;
    opened = true;
    running = live;
    if (live) {
        build = Mono3DS::running_build;
    } else if (title && !filename.empty()) {
        auto loader = Loader::GetLoader(filename);
        if (loader && (loader->GetFileType() == Loader::FileType::CCI ||
                       loader->GetFileType() == Loader::FileType::CXI))
            build = static_cast<Loader::AppLoader_NCCH&>(*loader).InspectPresentationBuild();
    }
    if (!build.text || build.title != title) {
        build = {};
        status->setText(tr("No verified executable. External profiles are disabled."));
        tools->setEnabled(false);
        return;
    }
    profile = Mono3DS::ReadProfile(build);
    if (profile && profile->community)
        imported = profile->Encode();
    ShowProfile();
    for (int i = 0; i < Mono3DS::Count; ++i) {
        if (auto* box = pane->findChild<QComboBox*>(Key(i)))
            connect(box, &QComboBox::currentIndexChanged, this, [this] { Describe(); });
        else
            connect(pane->findChild<QSpinBox*>(Key(i)), &QSpinBox::valueChanged, this,
                    [this] { Describe(); });
    }
}

void MonoProfileEditor::Describe() {
    if (filling || !build.text)
        return;
    QString summary = Official(build);
    if (profile) {
        auto p = *profile;
        ReadControls(p);
        const bool community = p.community && p.Encode() == imported;
        summary = (community ? tr("Community") : tr("Custom")) + QStringLiteral(" · ") +
                  name->text() + QStringLiteral(" · ") + author->text() + QStringLiteral(" · ") +
                  version->text();
    } else if (!restore && QFile::exists(LocalPath())) {
        summary += tr(" · Saved profile ignored. Import a matching version or restore official defaults.");
    }
    status->setText(summary + tr("\nTitle %1 · Revision %2 · Text %3")
                                  .arg(build.title, 16, 16, QLatin1Char('0'))
                                  .arg(build.revision)
                                  .arg(build.text, 16, 16, QLatin1Char('0')));
}

void MonoProfileEditor::ShowProfile() {
    filling = true;
    fields->setVisible(profile.has_value());
    if (profile) {
        name->setText(QString::fromStdString(profile->name));
        author->setText(QString::fromStdString(profile->author));
        version->setText(QString::fromStdString(profile->version));
        for (int i = 0; i < 4; ++i)
            crop[i]->setValue(profile->crop[i]);
    }
    for (int i = 0; i < Mono3DS::Count; ++i) {
        const auto& option = Mono3DS::options[i];
        const int value = profile   ? profile->values[i]
                          : restore ? option.GetDefault()
                                    : option.GetValue();
        if (auto* box = pane->findChild<QComboBox*>(Key(i))) {
            QSignalBlocker guard(box);
            if (i == Mono3DS::Mode) {
                auto* model = static_cast<QStandardItemModel*>(box->model());
                for (int j = 0; j < box->count(); ++j)
                    model->item(j)->setEnabled(!profile || (profile->states & (1u << j)));
            }
            box->setCurrentIndex(value);
        } else {
            pane->findChild<QSpinBox*>(Key(i))->setValue(value);
        }
    }
    filling = false;
    Describe();
}

void MonoProfileEditor::ReadControls(Mono3DS::PresentationProfile& p) const {
    if (profile) {
        p.name = name->text().toStdString();
        p.author = author->text().toStdString();
        p.version = version->text().toStdString();
        for (int i = 0; i < 4; ++i)
            p.crop[i] = crop[i]->value();
    }
    for (int i = 0; i < Mono3DS::Count; ++i) {
        auto* combo = pane->findChild<QComboBox*>(Key(i));
        p.values[i] = combo ? combo->currentIndex() : pane->findChild<QSpinBox*>(Key(i))->value();
    }
}

bool MonoProfileEditor::Valid(const Mono3DS::PresentationProfile& p) {
    if (Mono3DS::ParseProfile(p.Encode()))
        return true;
    QMessageBox::warning(this, tr("Mono3DS profile"),
                         tr("Use non-empty printable ASCII metadata, distinct shortcuts and a crop "
                            "inside 320 × 240."));
    return false;
}

void MonoProfileEditor::Import() {
    const auto path =
        QFileDialog::getOpenFileName(this, tr("Import profile"), {}, tr("Mono3DS (*.mono)"));
    if (path.isEmpty())
        return;
    QFile file(path);
    std::optional<Mono3DS::PresentationProfile> parsed;
    if (file.open(QIODevice::ReadOnly) && file.size() <= qint64(Mono3DS::MaxProfileBytes))
        parsed = Mono3DS::ParseProfile(file.read(Mono3DS::MaxProfileBytes + 1).toStdString());
    if (!parsed || !parsed->Supports(build)) {
        QMessageBox::warning(
            this, tr("Import rejected"),
            parsed
                ? tr("This profile does not match the title, revision and text fingerprint shown here. "
                     "Choose a matching profile or create one with New custom.")
                : tr("Cannot read this profile. Select a Mono3DS-1 .mono file up to 8 KB. "
                     "Export this game's settings for a working example."));
        return;
    }
    profile = std::move(parsed);
    profile->community = true;
    imported = profile->Encode();
    restore = false;
    ShowProfile();
}

bool MonoProfileEditor::Write(const QString& path, const std::string& bytes) {
    QSaveFile file(path);
    const auto size = static_cast<qint64>(bytes.size());
    if (file.open(QIODevice::WriteOnly) && file.write(bytes.data(), size) == size && file.commit())
        return true;
    QMessageBox::warning(this, tr("Could not save profile"), file.errorString());
    return false;
}

void MonoProfileEditor::Export() {
    auto p = profile.value_or(Mono3DS::PresentationProfile{});
    if (!profile) {
        p.name = "My layout";
        p.author = "Local";
        p.version = "1";
        p.builds = {build};
    }
    ReadControls(p);
    if (!Valid(p))
        return;
    const auto path = QFileDialog::getSaveFileName(
        this, tr("Export profile"), QStringLiteral("layout.mono"), tr("Mono3DS (*.mono)"));
    if (path.isEmpty())
        return;
    if (!path.endsWith(QStringLiteral(".mono"), Qt::CaseInsensitive) ||
        QFileInfo(path).absoluteDir() == QFileInfo(LocalPath()).absoluteDir()) {
        QMessageBox::warning(this, tr("Export profile"),
                             tr("Choose a .mono file outside the managed custom folder."));
        return;
    }
    Write(path, p.Encode());
}

bool MonoProfileEditor::Save() {
    if (!opened || !build.text)
        return true;
    if (profile) {
        auto p = *profile;
        ReadControls(p);
        if (!Valid(p))
            return false;
        const auto data = p.Encode();
        p.community = p.community && data == imported;
        QDir().mkpath(QFileInfo(LocalPath()).absolutePath());
        if (!Write(LocalPath(), (p.community ? "community\n" : "custom\n") + data))
            return false;
        profile = std::move(p);
    } else if (restore && QFile::exists(LocalPath()) && !QFile::remove(LocalPath())) {
        QMessageBox::warning(this, tr("Mono3DS profile"), tr("Cannot remove the saved profile."));
        return false;
    }
    if (running)
        Mono3DS::ActivateProfile(profile ? &*profile : nullptr);
    restore = false;
    return true;
}
