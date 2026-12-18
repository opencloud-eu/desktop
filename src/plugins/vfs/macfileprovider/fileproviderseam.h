// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: 2026 Hannah von Reth <h.vonreth@opencloud.eu>

#pragma once

#include <QString>
#include <QtPlugin>

#include <functional>

namespace OCC {

class FileProviderSeam
{
public:
    using DatalessCheck = std::function<bool(const QString &absolutePath)>;

    virtual ~FileProviderSeam() = default;
    virtual void setDatalessCheck(const DatalessCheck &check) = 0;
};

}

Q_DECLARE_INTERFACE(OCC::FileProviderSeam, "eu.opencloud.FileProviderSeam")
