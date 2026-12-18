// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: 2026 Hannah von Reth <h.vonreth@opencloud.eu>

#import <FileProvider/FileProvider.h>

NS_ASSUME_NONNULL_BEGIN

@interface OCItemId : NSObject

@property (readonly, copy) NSString *space;
@property (readonly, copy) NSString *fileId;

+ (instancetype)idWithIdentifier:(NSFileProviderItemIdentifier)identifier;
+ (instancetype)idWithSpace:(NSString *)space fileId:(NSString *)fileId;

- (NSFileProviderItemIdentifier)identifier;
- (NSDictionary *)arguments;

@end

@interface OCFileProviderItem : NSObject <NSFileProviderItem>

- (instancetype)initWithDictionary:(NSDictionary *)dictionary;

+ (NSArray<OCFileProviderItem *> *)itemsFromArray:(NSArray *)array;

@property (readonly) NSString *space;
@property (readonly) NSDictionary *dictionary;
@property (readonly) BOOL isDirectory;

- (instancetype)trashedItem;
- (instancetype)itemWithIdentifier:(NSFileProviderItemIdentifier)identifier;

@end

NS_ASSUME_NONNULL_END
