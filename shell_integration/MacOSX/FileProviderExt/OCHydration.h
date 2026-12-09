// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: 2026 Hannah von Reth <h.vonreth@opencloud.eu>

#import <FileProvider/FileProvider.h>

@class OCItemId;
@class OCSocketClient;

NS_ASSUME_NONNULL_BEGIN

typedef void (^OCHydrationCompletion)(NSURL *_Nullable fileContents, NSFileProviderItem _Nullable item, NSError *_Nullable error);

@interface OCHydration : NSObject

+ (NSProgress *)hydrateItem:(OCItemId *)itemId
                    account:(NSString *)account
                     client:(OCSocketClient *)client
                  targetURL:(NSURL *)targetURL
                 completion:(OCHydrationCompletion)completion;

@end

NS_ASSUME_NONNULL_END
