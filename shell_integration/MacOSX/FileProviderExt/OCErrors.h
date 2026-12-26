// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: 2026 Hannah von Reth <h.vonreth@opencloud.eu>

#import <FileProvider/FileProvider.h>

NS_ASSUME_NONNULL_BEGIN

NSError *OCFileProviderError(NSError *error);

BOOL OCIsFileProviderError(NSError *_Nullable error, NSFileProviderErrorCode code);

NSError *OCCancelledError(void);

NSError *OCCannotSynchronizeError(NSString *message);

NS_ASSUME_NONNULL_END
