// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: Erik Verbruggen <erik@verbruggen.consulting>

#ifndef PLATFORM_H
#define PLATFORM_H

#include <QCoreApplication>
#include <QString>

#include <memory>

#include "opencloudsynclib.h"

namespace OCC {

/**
 * @brief The Platform is the baseclass for all platform classes, which in turn implement platform
 *        specific functionality for the GUI.
 */
class OPENCLOUD_SYNC_EXPORT Platform : public QObject
{
    Q_OBJECT
public:
    enum class Type { Gui, Terminal };
    static std::unique_ptr<Platform> create(Type t);

    virtual void setApplication(QCoreApplication *application);

    virtual void startServices();

    Type type() const;

Q_SIGNALS:
    void requestAttention();

protected:
    Platform(Type t);

private:
    Type _type;
};

} // OCC namespace

#endif // PLATFORM_H
