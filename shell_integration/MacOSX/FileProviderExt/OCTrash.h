// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: 2026 Hannah von Reth <h.vonreth@opencloud.eu>

#import <FileProvider/FileProvider.h>

@class OCFileProviderItem;

NS_ASSUME_NONNULL_BEGIN

@interface OCTrash : NSObject <NSFileProviderEnumerator>

- (instancetype)initWithURL:(NSURL *)url;

- (void)addItem:(OCFileProviderItem *)item;
- (BOOL)removeItemWithIdentifier:(NSFileProviderItemIdentifier)identifier;
- (nullable OCFileProviderItem *)itemWithIdentifier:(NSFileProviderItemIdentifier)identifier;
- (NSArray<OCFileProviderItem *> *)items;
- (void)addReplacedIdentifier:(NSFileProviderItemIdentifier)identifier;
- (NSArray<NSFileProviderItemIdentifier> *)takeReplacedIdentifiers;

@end

NS_ASSUME_NONNULL_END
