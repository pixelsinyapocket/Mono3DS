// Mono3DS contributors, GPLv3 or later. See LICENSE.txt.
#pragma once

#include <QWidget>
#include "core/frontend/mono_presentation.h"

class QLabel;
class QLineEdit;
class QSpinBox;

class MonoProfileEditor final : public QWidget {
public:
    explicit MonoProfileEditor(QWidget* pane);
    void Open(u64 title, const std::string& filename, bool running);
    bool Save();
    bool HasProfile() const {
        return profile.has_value();
    }

private:
    void Import();
    void Export();
    void ShowProfile();
    void Describe();
    void ReadControls(Mono3DS::PresentationProfile& result) const;
    bool Valid(const Mono3DS::PresentationProfile& result);
    bool Write(const QString& path, const std::string& data);
    QString LocalPath() const;

    QWidget* pane;
    QLabel* status;
    QWidget* tools;
    QWidget* fields;
    QLineEdit *name, *author, *version;
    std::array<QSpinBox*, 4> crop{};
    Mono3DS::BuildId build;
    std::optional<Mono3DS::PresentationProfile> profile;
    std::string imported;
    bool opened{}, restore{}, running{}, filling{};
};
