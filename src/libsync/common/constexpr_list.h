// SPDX-License-Identifier: LGPL-2.1-or-later
// SPDX-FileCopyrightText: Hannah von Reth <hannah.vonreth@owncloud.com>

#pragma once

#include <qglobal.h>

// https://gcc.gnu.org/bugzilla/show_bug.cgi?id=102921
// we hope it will be fixed in GCC >= 13
#if !defined(Q_CC_GNU) || Q_CC_GNU >= 1300
#define constexpr_list constexpr
#else
#define constexpr_list inline
#endif