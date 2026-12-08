// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: Hannah von Reth <hannah.vonreth@owncloud.com>

#pragma once

#include "common/chronoelapsedtimer.h"

#include <QObject>

#include <unordered_map>

namespace OCC {

class FolderMan;
class Folder;

class ETagWatcher : public QObject
{
    Q_OBJECT
public:
    ETagWatcher(FolderMan *folderMan, QObject *parent);

private:
    FolderMan *_folderMan;

    std::unordered_map<Folder *, QString> _lastEtagJob;
};

}
