// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: 2026 Hannah von Reth <h.vonreth@opencloud.eu>

#import <FileProvider/FileProvider.h>

NS_ASSUME_NONNULL_BEGIN

@interface OCFileProviderExtension : NSObject <NSFileProviderReplicatedExtension, NSFileProviderCustomAction>
@end

NS_ASSUME_NONNULL_END
