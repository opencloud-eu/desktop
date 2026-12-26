// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: 2026 Hannah von Reth <h.vonreth@opencloud.eu>

#import "OCErrors.h"

#import "OCSocketClient.h"

NSError *OCFileProviderError(NSError *error)
{
    if (![error.domain isEqualToString:OCSocketErrorDomain]) {
        return error;
    }
    static NSDictionary<NSString *, NSNumber *> *codes;
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        codes = @{
            @"notFound" : @(NSFileProviderErrorNoSuchItem),
            @"anchorExpired" : @(NSFileProviderErrorSyncAnchorExpired),
            @"unavailable" : @(NSFileProviderErrorServerUnreachable),
            @"conflict" : @(NSFileProviderErrorFilenameCollision),
            @"excluded" : @(NSFileProviderErrorExcludedFromSync),
            @"rejected" : @(NSFileProviderErrorDeletionRejected),
            @"notEmpty" : @(NSFileProviderErrorDirectoryNotEmpty),
            @"quota" : @(NSFileProviderErrorInsufficientQuota),
            @"auth" : @(NSFileProviderErrorNotAuthenticated),
            @"cannotSync" : @(NSFileProviderErrorCannotSynchronize),
        };
    });
    NSNumber *code = codes[error.userInfo[OCSocketErrorCodeKey]];
    return [NSError errorWithDomain:NSFileProviderErrorDomain
                               code:code ? code.integerValue : NSFileProviderErrorCannotSynchronize
                           userInfo:@{NSLocalizedDescriptionKey : error.localizedDescription}];
}

BOOL OCIsFileProviderError(NSError *error, NSFileProviderErrorCode code)
{
    return [error.domain isEqualToString:NSFileProviderErrorDomain] && error.code == code;
}

NSError *OCCancelledError(void)
{
    return [NSError errorWithDomain:NSCocoaErrorDomain code:NSUserCancelledError userInfo:nil];
}

NSError *OCCannotSynchronizeError(NSString *message)
{
    return [NSError errorWithDomain:NSFileProviderErrorDomain code:NSFileProviderErrorCannotSynchronize userInfo:@{NSLocalizedDescriptionKey : message}];
}
