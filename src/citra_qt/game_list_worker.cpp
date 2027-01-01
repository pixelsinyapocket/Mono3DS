// Copyright 2018-2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

// Copyright 2018 yuzu emulator team
// Licensed under GPLv2 or any later version
// Refer to the misc/licenses/gplv2.txt file included.

#include <memory>
#include <string>
#include <utility>
#include <vector>
#include <QDir>
#include <QFile>
#include <QRegularExpression>
#include <QtEndian>
#include <QFileInfo>
#include "citra_qt/compatibility_list.h"
#include "citra_qt/game_list.h"
#include "citra_qt/game_list_p.h"
#include "citra_qt/game_list_worker.h"
#include "citra_qt/uisettings.h"
#include "common/common_paths.h"
#include "common/file_util.h"
#include "core/hle/service/am/am.h"
#include "core/hle/service/fs/archive.h"
#include "core/loader/loader.h"

namespace {
bool HasSupportedFileExtension(const std::string& file_name) {
    const QFileInfo file = QFileInfo(QString::fromStdString(file_name));
    return GameList::supported_file_extensions.contains(file.suffix(), Qt::CaseInsensitive);
}
} // Anonymous namespace

GameListWorker::GameListWorker(QVector<UISettings::GameDir>& game_dirs,
                               const CompatibilityList& compatibility_list,
                               const PlayTime::PlayTimeManager& play_time_manager_)
    : game_dirs(game_dirs), compatibility_list(compatibility_list),
      play_time_manager{play_time_manager_} {}

GameListWorker::~GameListWorker() = default;

void GameListWorker::AddFstEntriesToGameList(const std::string& dir_path, unsigned int recursion,
                                             GameListDir* parent_dir,
                                             Service::FS::MediaType media_type) {
    const auto callback = [this, recursion, parent_dir,
                           media_type](u64* num_entries_out, const std::string& directory,
                                       const std::string& virtual_name) -> bool {
        if (stop_processing) {
            // Breaks the callback loop.
            return false;
        }

        const std::string physical_name = directory + DIR_SEP + virtual_name;
        const bool is_dir = FileUtil::IsDirectory(physical_name);
        if (!is_dir && HasSupportedFileExtension(physical_name)) {
#ifdef _WIN32
            const QString nds_path = QString::fromStdString(physical_name);
            if (nds_path.endsWith(QStringLiteral(".nds"), Qt::CaseInsensitive)) {
                QFile f(nds_path);
                if (!f.open(QIODevice::ReadOnly) || f.size() < 512)
                    return true;
                auto* row = new GameListItemPath(nds_path, {}, 0, 0, Service::FS::MediaType::SDMC, false, false);
                auto title = QFileInfo(nds_path).completeBaseName();
                title.remove(QRegularExpression(QStringLiteral(R"(^\d{4} - )")));
                title.remove(QRegularExpression(QStringLiteral(R"((?:\s*\([^()]*\))+$)")));
                title.replace(QRegularExpression(QStringLiteral("^Pokemon(?: -)? ")),
                              QStringLiteral("Pokémon "));
                row->setData(title, GameListItemPath::TitleRole);
                row->setData(nds_path, Qt::ToolTipRole);
                row->setData(QStringLiteral("Nintendo DS"), GameListItemPath::ProfileRole);
                // The banner is stored as 16 tiled 4-bpp blocks, with a BGR555 palette.
                if (UISettings::values.game_list_icon_size.GetValue() != UISettings::GameListIconSize::NoIcon && f.seek(0x68)) {
                    const auto offset = f.read(4);
                    if (offset.size() == 4 && f.seek(qFromLittleEndian<quint32>(offset.data()))) {
                        const auto banner = f.read(0x240);
                        if (banner.size() == 0x240 && banner[0] != 0) {
                            QImage icon(32, 32, QImage::Format_ARGB32);
                            for (int y = 0; y < 32; ++y) {
                                for (int x = 0; x < 32; ++x) {
                                    int tile = (y / 8) * 4 + x / 8;
                                    int pixel = 32 + tile * 32 + (y % 8) * 4 + (x % 8) / 2;
                                    int index = (quint8(banner[pixel]) >> (4 * (x & 1))) & 15;
                                    auto c = qFromLittleEndian<quint16>(banner.data() + 544 + index * 2);
                                    icon.setPixel(x, y, index ? qRgb((c & 31)*255/31, ((c >> 5)&31)*255/31,
                                        ((c >> 10)&31)*255/31) : 0);
                                }
                            }
                            row->setData(QPixmap::fromImage(icon), Qt::DecorationRole);
                        }
                    }
                }
                emit EntryReady({row, new GameListItemCompat(QStringLiteral("99")),
                                 new GameListItem(QStringLiteral("DS")),
                                 new GameListItem(QStringLiteral("Nintendo DS")),
                                 new GameListItemSize(f.size()), new GameListItemPlayTime(0)}, parent_dir);
                return true;
            }
#endif
            std::unique_ptr<Loader::AppLoader> loader = Loader::GetLoader(physical_name);
            if (!loader) {
                return true;
            }

            bool executable = false;
            const auto res = loader->IsExecutable(executable);
            if (!executable && res != Loader::ResultStatus::ErrorEncrypted) {
                return true;
            }

            u64 program_id = 0;
            loader->ReadProgramId(program_id);

            u64 extdata_id = 0;
            loader->ReadExtdataId(extdata_id);

            std::vector<u8> smdh;
            loader->ReadIcon(smdh, true);

            const auto system_title = ((program_id >> 32) & 0xFFFFFFFF) == 0x00040010;
            if (Loader::IsValidSMDH(smdh)) {
                if (system_title) {
                    auto smdh_struct = reinterpret_cast<Loader::SMDH*>(smdh.data());
                    if (!smdh_struct->flags.visible) {
                        // Skip system titles without the visible flag.
                        return true;
                    }
                }
            } else if (UISettings::values.game_list_hide_no_icon || system_title) {
                // Skip this invalid entry
                return true;
            }

            auto it = FindMatchingCompatibilityEntry(compatibility_list, program_id);

            // The game list uses this as compatibility number for untested games
            QString compatibility(QStringLiteral("99"));
            if (it != compatibility_list.end())
                compatibility = it->second.first;

            emit EntryReady(
                {
                    new GameListItemPath(QString::fromStdString(physical_name), smdh, program_id,
                                         extdata_id, media_type,
                                         res == Loader::ResultStatus::ErrorEncrypted,
                                         loader->GetFileType() == Loader::FileType::CCI),
                    new GameListItemCompat(compatibility),
                    new GameListItemRegion(smdh),
                    new GameListItem(QString::fromStdString(
                        Loader::GetFileTypeString(loader->GetFileType(), loader->IsFileCompressed(),
                                                  loader->IsFileBundle()))),
                    new GameListItemSize(FileUtil::GetSize(physical_name)),
                    new GameListItemPlayTime(play_time_manager.GetPlayTime(program_id)),
                },
                parent_dir);

        } else if (is_dir && recursion > 0) {
            watch_list.append(QString::fromStdString(physical_name));
            AddFstEntriesToGameList(physical_name, recursion - 1, parent_dir, media_type);
        }

        return true;
    };

    FileUtil::ForeachDirectoryEntry(nullptr, dir_path, callback);
}

void GameListWorker::run() {
    stop_processing = false;
    for (UISettings::GameDir& game_dir : game_dirs) {
        if (game_dir.path == QStringLiteral("INSTALLED")) {
            QString games_path =
                QString::fromStdString(FileUtil::GetUserPath(FileUtil::UserPath::SDMCDir)) +
                QStringLiteral("Nintendo "
                               "3DS/00000000000000000000000000000000/"
                               "00000000000000000000000000000000/title/00040000");
            QString demos_path =
                QString::fromStdString(FileUtil::GetUserPath(FileUtil::UserPath::SDMCDir)) +
                QStringLiteral(
                    "Nintendo "
                    "3DS/00000000000000000000000000000000/00000000000000000000000000000000/title/"
                    "00040002");
            watch_list.append(games_path);
            watch_list.append(demos_path);
            auto* const game_list_dir = new GameListDir(game_dir, GameListItemType::InstalledDir);
            emit DirEntryReady(game_list_dir);
            AddFstEntriesToGameList(games_path.toStdString(), 2, game_list_dir,
                                    Service::FS::MediaType::SDMC);
            AddFstEntriesToGameList(demos_path.toStdString(), 2, game_list_dir,
                                    Service::FS::MediaType::SDMC);
        } else if (game_dir.path == QStringLiteral("SYSTEM")) {
            QString path =
                QString::fromStdString(FileUtil::GetUserPath(FileUtil::UserPath::NANDDir)) +
                QStringLiteral("00000000000000000000000000000000/title/00040010");
            watch_list.append(path);
            auto* const game_list_dir = new GameListDir(game_dir, GameListItemType::SystemDir);
            emit DirEntryReady(game_list_dir);
            AddFstEntriesToGameList(path.toStdString(), 2, game_list_dir,
                                    Service::FS::MediaType::NAND);
        } else {
            watch_list.append(game_dir.path);
            auto* const game_list_dir = new GameListDir(game_dir);
            emit DirEntryReady(game_list_dir);
            AddFstEntriesToGameList(game_dir.path.toStdString(), game_dir.deep_scan ? 256 : 0,
                                    game_list_dir, Service::FS::MediaType::GameCard);
        }
    }

    emit Finished(watch_list);
}

void GameListWorker::Cancel() {
    this->disconnect();
    stop_processing = true;
}
