// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: 2026 Hannah von Reth <h.vonreth@opencloud.eu>

#import "OCTrash.h"

#import "OCFileProviderItem.h"

@implementation OCTrash {
    NSURL *_url;
    NSMutableDictionary<NSString *, NSDictionary *> *_items;
    NSMutableArray<NSFileProviderItemIdentifier> *_replaced;
}

- (instancetype)initWithURL:(NSURL *)url
{
    if (self = [super init]) {
        _url = url;
        NSDictionary *stored = [NSDictionary dictionaryWithContentsOfURL:url error:nil];
        _items = stored ? stored.mutableCopy : [NSMutableDictionary dictionary];
        _replaced = [NSMutableArray array];
    }
    return self;
}

- (void)save
{
    [_items writeToURL:_url error:nil];
}

- (void)addItem:(OCFileProviderItem *)item
{
    @synchronized(self) {
        _items[item.itemIdentifier] = item.dictionary;
        [self save];
    }
}

- (BOOL)removeItemWithIdentifier:(NSFileProviderItemIdentifier)identifier
{
    @synchronized(self) {
        if (!_items[identifier]) {
            return NO;
        }
        [_items removeObjectForKey:identifier];
        [self save];
        return YES;
    }
}

- (nullable OCFileProviderItem *)itemWithIdentifier:(NSFileProviderItemIdentifier)identifier
{
    @synchronized(self) {
        NSDictionary *dictionary = _items[identifier];
        return dictionary ? [[OCFileProviderItem alloc] initWithDictionary:dictionary] : nil;
    }
}

- (NSArray<OCFileProviderItem *> *)items
{
    @synchronized(self) {
        return [OCFileProviderItem itemsFromArray:_items.allValues];
    }
}

- (void)addReplacedIdentifier:(NSFileProviderItemIdentifier)identifier
{
    @synchronized(self) {
        [_replaced addObject:identifier];
    }
}

- (NSArray<NSFileProviderItemIdentifier> *)takeReplacedIdentifiers
{
    @synchronized(self) {
        NSArray *out = _replaced.copy;
        [_replaced removeAllObjects];
        return out;
    }
}

- (void)invalidate
{
}

- (void)enumerateItemsForObserver:(id<NSFileProviderEnumerationObserver>)observer startingAtPage:(NSFileProviderPage)page
{
    NSArray *items = self.items;
    if (items.count > 0) {
        [observer didEnumerateItems:items];
    }
    [observer finishEnumeratingUpToPage:nil];
}

- (void)enumerateChangesForObserver:(id<NSFileProviderChangeObserver>)observer fromSyncAnchor:(NSFileProviderSyncAnchor)syncAnchor
{
    [observer finishEnumeratingChangesUpToSyncAnchor:syncAnchor moreComing:NO];
}

- (void)currentSyncAnchorWithCompletionHandler:(void (^)(NSFileProviderSyncAnchor _Nullable))completionHandler
{
    completionHandler([@"trash" dataUsingEncoding:NSUTF8StringEncoding]);
}

@end
