// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: 2026 Hannah von Reth <h.vonreth@opencloud.eu>

#import <FileProvider/FileProvider.h>

@class OCSocketClient;
@class OCTrash;

NS_ASSUME_NONNULL_BEGIN

@interface OCFileProviderEnumerator : NSObject <NSFileProviderEnumerator>

- (instancetype)initWithContainer:(NSFileProviderItemIdentifier)container account:(NSString *)account client:(OCSocketClient *)client trash:(OCTrash *)trash;

@end

NS_ASSUME_NONNULL_END
