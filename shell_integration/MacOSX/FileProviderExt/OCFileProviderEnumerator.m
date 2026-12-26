// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: 2026 Hannah von Reth <h.vonreth@opencloud.eu>

#import "OCFileProviderEnumerator.h"

#import "OCErrors.h"
#import "OCFileProviderItem.h"
#import "OCSocketClient.h"
#import "OCTrash.h"

#import <os/log.h>

@implementation OCFileProviderEnumerator {
    NSFileProviderItemIdentifier _container;
    NSString *_account;
    OCSocketClient *_client;
    OCTrash *_trash;
    os_log_t _log;
}

- (instancetype)initWithContainer:(NSFileProviderItemIdentifier)container account:(NSString *)account client:(OCSocketClient *)client trash:(OCTrash *)trash
{
    if (self = [super init]) {
        _container = [container copy];
        _account = [account copy];
        _client = client;
        _trash = trash;
        _log = os_log_create(NSBundle.mainBundle.bundleIdentifier.UTF8String, "enumerator");
    }
    return self;
}

- (BOOL)isWorkingSet
{
    return [_container isEqualToString:NSFileProviderWorkingSetContainerItemIdentifier];
}

- (void)invalidate
{
}

- (NSDictionary *)listArgumentsWithCursor:(NSString *)cursor
{
    if (self.isWorkingSet) {
        return @{@"account" : _account, @"space" : @"", @"parentId" : @"*", @"cursor" : cursor};
    }
    OCItemId *container = [OCItemId idWithIdentifier:_container];
    return @{@"account" : _account, @"space" : container.space, @"parentId" : container.fileId, @"cursor" : cursor};
}

- (void)enumerateItemsForObserver:(id<NSFileProviderEnumerationObserver>)observer startingAtPage:(NSFileProviderPage)page
{
    NSString *cursor = @"";
    if (![page isEqual:NSFileProviderInitialPageSortedByName] && ![page isEqual:NSFileProviderInitialPageSortedByDate]) {
        cursor = [[NSString alloc] initWithData:page encoding:NSUTF8StringEncoding] ?: @"";
    }
    os_log_debug(_log, "list %{public}@ cursor '%{public}@'", _container, cursor);
    [_client sendCommand:@"V2/VFS_LIST_ITEMS"
               arguments:[self listArgumentsWithCursor:cursor]
                 handler:^BOOL(NSDictionary *arguments, NSError *error) {
                     if (error) {
                         [observer finishEnumeratingWithError:OCFileProviderError(error)];
                         return NO;
                     }
                     NSArray *items = [OCFileProviderItem itemsFromArray:arguments[@"items"] ?: @[]];
                     NSString *nextCursor = arguments[@"nextCursor"];
                     if (self.isWorkingSet && nextCursor.length == 0) {
                         items = [items arrayByAddingObjectsFromArray:self->_trash.items];
                     }
                     if (items.count > 0) {
                         [observer didEnumerateItems:items];
                     }
                     [observer finishEnumeratingUpToPage:nextCursor.length > 0 ? [nextCursor dataUsingEncoding:NSUTF8StringEncoding] : nil];
                     return NO;
                 }];
}

- (void)enumerateChangesForObserver:(id<NSFileProviderChangeObserver>)observer fromSyncAnchor:(NSFileProviderSyncAnchor)syncAnchor
{
    if (!self.isWorkingSet) {
        [observer finishEnumeratingChangesUpToSyncAnchor:syncAnchor moreComing:NO];
        return;
    }
    NSArray *replaced = [_trash takeReplacedIdentifiers];
    if (replaced.count > 0) {
        [observer didDeleteItemsWithIdentifiers:replaced];
        [observer finishEnumeratingChangesUpToSyncAnchor:syncAnchor moreComing:YES];
        return;
    }
    NSString *since = [[NSString alloc] initWithData:syncAnchor encoding:NSUTF8StringEncoding] ?: @"";
    os_log_debug(_log, "changes since '%{public}@'", since);
    [_client sendCommand:@"V2/VFS_GET_CHANGES"
               arguments:@{@"account" : _account, @"since" : since}
                 handler:^BOOL(NSDictionary *arguments, NSError *error) {
                     if (error) {
                         [observer finishEnumeratingWithError:OCFileProviderError(error)];
                         return NO;
                     }
                     NSArray *changed = [OCFileProviderItem itemsFromArray:arguments[@"changed"] ?: @[]];
                     if (changed.count > 0) {
                         [observer didUpdateItems:changed];
                     }
                     NSMutableArray *removed = [NSMutableArray array];
                     for (NSDictionary *item in arguments[@"removed"]) {
                         if (![item isKindOfClass:NSDictionary.class]) {
                             continue;
                         }
                         NSFileProviderItemIdentifier identifier = [OCItemId idWithSpace:item[@"space"] fileId:item[@"fileId"]].identifier;
                         if (![self->_trash itemWithIdentifier:identifier]) {
                             [removed addObject:identifier];
                         }
                     }
                     if (removed.count > 0) {
                         [observer didDeleteItemsWithIdentifiers:removed];
                     }
                     NSData *anchor = [arguments[@"anchor"] dataUsingEncoding:NSUTF8StringEncoding];
                     [observer finishEnumeratingChangesUpToSyncAnchor:anchor moreComing:[arguments[@"more"] boolValue]];
                     return NO;
                 }];
}

- (void)currentSyncAnchorWithCompletionHandler:(void (^)(NSFileProviderSyncAnchor _Nullable))completionHandler
{
    [_client sendCommand:@"V2/VFS_GET_CHANGES"
               arguments:@{@"account" : _account, @"since" : @""}
                 handler:^BOOL(NSDictionary *arguments, NSError *error) {
                     completionHandler(error ? nil : [arguments[@"anchor"] dataUsingEncoding:NSUTF8StringEncoding]);
                     return NO;
                 }];
}

@end
