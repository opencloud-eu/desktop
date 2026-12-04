// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: Erik Verbruggen <erik@verbruggen.consulting>

#include "platform.h"

#include <QNetworkProxyFactory>

#if defined(Q_OS_WIN)
#include "platform_win.h"
#elif defined(Q_OS_MACOS)
#include "platform_mac.h"
#else
#include "platform_unix.h"
#endif

#include "configfile.h"


#ifdef CRASHREPORTER_EXECUTABLE
#include <QDir>
#include <libcrashreporter-handler/Handler.h>
#endif

#include <QApplication>
#include <QFontDatabase>

namespace OCC {

Platform::Platform(Type t)
    : _type(t)
{
}

void Platform::setApplication([[maybe_unused]] QCoreApplication *application)
{
#ifdef CRASHREPORTER_EXECUTABLE
    if (ConfigFile().crashReporter()) {
        auto *crashHandler =
            new CrashReporter::Handler(QDir::tempPath(), true, QStringLiteral("%1/" CRASHREPORTER_EXECUTABLE).arg(application->applicationDirPath()));
        connect(application, &QCoreApplication::aboutToQuit, this, [crashHandler] { delete crashHandler; });
    }
#endif
}

void Platform::startServices() { }

Platform::Type Platform::type() const
{
    return _type;
}

std::unique_ptr<Platform> Platform::create(Type t)
{
    // we need to make sure the platform class is initialized before a Q(Core)Application has been set up
    // the constructors run some initialization code that affects Qt's initialization
    Q_ASSERT(QCoreApplication::instance() == nullptr);

    QNetworkProxyFactory::setUseSystemConfiguration(true);

    return std::unique_ptr<Platform>{
#if defined(Q_OS_WIN)
        new WinPlatform(t)
#elif defined(Q_OS_LINUX)
        new UnixPlatform(t)
#elif defined(Q_OS_MAC)
        new MacPlatform(t)
#else
#error Unsupported platform
#endif
    };
}

} // OCC namespace
