// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: 2026 Hannah von Reth <h.vonreth@opencloud.eu>

#import "OCFileProviderExtension.h"

#import "OCErrors.h"
#import "OCFileProviderEnumerator.h"
#import "OCFileProviderItem.h"
#import "OCHydration.h"
#import "OCSocketClient.h"
#import "OCTrash.h"

#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>
#import <sys/stat.h>

#import <os/log.h>

static const NSInteger ProtocolVersion = 1;

typedef void (^OCItemCompletion)(NSFileProviderItem _Nullable, NSFileProviderItemFields, BOOL, NSError *_Nullable);
typedef void (^OCReply)(NSDictionary *_Nullable arguments, NSError *_Nullable error);

@implementation OCFileProviderExtension {
    NSFileProviderDomain *_domain;
    NSFileProviderManager *_manager;
    OCSocketClient *_client;
    OCTrash *_trash;
    os_log_t _log;
}

- (instancetype)initWithDomain:(NSFileProviderDomain *)domain
{
    if (self = [super init]) {
        _domain = domain;
        _manager = [NSFileProviderManager managerForDomain:domain];
        _log = os_log_create(NSBundle.mainBundle.bundleIdentifier.UTF8String, "extension");
        NSString *group = NSBundle.mainBundle.infoDictionary[@"OCAppGroupIdentifier"];
        NSURL *container = [NSFileManager.defaultManager containerURLForSecurityApplicationGroupIdentifier:group];
        NSString *socketPath = [container.path stringByAppendingPathComponent:@"s"];
        os_log(_log, "domain %{public}@ socket %{public}@", domain.identifier, socketPath);
        _client = [[OCSocketClient alloc] initWithSocketPath:socketPath protocolVersion:ProtocolVersion];
        NSString *trashName = [NSString stringWithFormat:@"trash-%@.plist", domain.identifier];
        _trash = [[OCTrash alloc] initWithURL:[container URLByAppendingPathComponent:trashName]];
    }
    return self;
}

- (void)invalidate
{
    os_log(_log, "invalidate domain %{public}@", _domain.identifier);
    [_client invalidate];
}

- (NSString *)account
{
    return _domain.identifier;
}

- (NSProgress *)send:(NSString *)command arguments:(NSDictionary *)arguments reply:(OCReply)reply
{
    NSProgress *progress = [NSProgress progressWithTotalUnitCount:1];
    NSMutableDictionary *withAccount = arguments.mutableCopy;
    withAccount[@"account"] = self.account;
    NSString *requestId = [_client sendCommand:command
                                     arguments:withAccount
                                       handler:^BOOL(NSDictionary *result, NSError *error) {
                                           reply(result, error ? OCFileProviderError(error) : nil);
                                           progress.completedUnitCount = 1;
                                           return NO;
                                       }];
    OCSocketClient *client = _client;
    progress.cancellationHandler = ^{ [client cancelRequest:requestId]; };
    return progress;
}

- (void)fetchItem:(OCItemId *)itemId reply:(void (^)(OCFileProviderItem *_Nullable item, NSError *_Nullable error))reply
{
    [self send:@"V2/VFS_GET_ITEM"
        arguments:itemId.arguments
            reply:^(NSDictionary *arguments, NSError *error) {
                if (OCIsFileProviderError(error, NSFileProviderErrorNoSuchItem)) {
                    error = [NSError fileProviderErrorForNonExistentItemWithIdentifier:itemId.identifier];
                }
                reply(error ? nil : [[OCFileProviderItem alloc] initWithDictionary:arguments[@"item"]], error);
            }];
}

- (NSProgress *)itemForIdentifier:(NSFileProviderItemIdentifier)identifier
                          request:(NSFileProviderRequest *)request
                completionHandler:(void (^)(NSFileProviderItem _Nullable, NSError *_Nullable))completionHandler
{
    if ([identifier isEqualToString:NSFileProviderTrashContainerItemIdentifier]) {
        completionHandler(nil, [NSError fileProviderErrorForNonExistentItemWithIdentifier:identifier]);
        return [NSProgress progressWithTotalUnitCount:0];
    }
    OCFileProviderItem *trashed = [_trash itemWithIdentifier:identifier];
    if (trashed) {
        completionHandler(trashed, nil);
        return [NSProgress progressWithTotalUnitCount:0];
    }
    OCItemId *itemId = [OCItemId idWithIdentifier:identifier];
    NSProgress *progress = [NSProgress progressWithTotalUnitCount:1];
    [self fetchItem:itemId
              reply:^(OCFileProviderItem *item, NSError *error) {
                  completionHandler(item, error);
                  progress.completedUnitCount = 1;
              }];
    return progress;
}

- (nullable id<NSFileProviderEnumerator>)enumeratorForContainerItemIdentifier:(NSFileProviderItemIdentifier)containerItemIdentifier
                                                                      request:(NSFileProviderRequest *)request
                                                                        error:(NSError *_Nullable *)error
{
    if ([containerItemIdentifier isEqualToString:NSFileProviderTrashContainerItemIdentifier]) {
        return _trash;
    }
    return [[OCFileProviderEnumerator alloc] initWithContainer:containerItemIdentifier account:self.account client:_client trash:_trash];
}

- (NSProgress *)fetchContentsForItemWithIdentifier:(NSFileProviderItemIdentifier)itemIdentifier
                                           version:(nullable NSFileProviderItemVersion *)requestedVersion
                                           request:(NSFileProviderRequest *)request
                                 completionHandler:(void (^)(NSURL *_Nullable, NSFileProviderItem _Nullable, NSError *_Nullable))completionHandler
{
    NSError *error;
    NSURL *directory = [_manager temporaryDirectoryURLWithError:&error];
    if (!directory) {
        completionHandler(nil, nil, error);
        return [NSProgress progressWithTotalUnitCount:0];
    }
    return [OCHydration hydrateItem:[OCItemId idWithIdentifier:itemIdentifier]
                            account:self.account
                             client:_client
                          targetURL:[directory URLByAppendingPathComponent:NSUUID.UUID.UUIDString]
                         completion:completionHandler];
}

- (NSProgress *)sendLocalChange:(NSDictionary *)arguments completion:(OCItemCompletion)completionHandler
{
    return [self send:@"V2/VFS_LOCAL_CHANGE"
            arguments:arguments
                reply:^(NSDictionary *reply, NSError *error) {
                    if (error) {
                        completionHandler(nil, 0, NO, error);
                        return;
                    }
                    NSDictionary *item = reply[@"item"];
                    completionHandler(item ? [[OCFileProviderItem alloc] initWithDictionary:item] : nil, 0, [reply[@"refetch"] boolValue], nil);
                }];
}

- (void)collisionErrorForName:(NSString *)name inParent:(OCItemId *)parent fallback:(NSError *)fallback reply:(void (^)(NSError *error))reply
{
    [self send:@"V2/VFS_LIST_ITEMS"
        arguments:@{@"space" : parent.space, @"parentId" : parent.fileId, @"cursor" : @""}
            reply:^(NSDictionary *arguments, NSError *error) {
                for (OCFileProviderItem *item in [OCFileProviderItem itemsFromArray:arguments[@"items"] ?: @[]]) {
                    if ([item.filename isEqualToString:name]) {
                        reply([NSError fileProviderErrorForCollisionWithItem:item]);
                        return;
                    }
                }
                reply(fallback);
            }];
}

- (NSProgress *)createItemBasedOnTemplate:(NSFileProviderItem)itemTemplate
                                   fields:(NSFileProviderItemFields)fields
                                 contents:(nullable NSURL *)url
                                  options:(NSFileProviderCreateItemOptions)options
                                  request:(NSFileProviderRequest *)request
                        completionHandler:(OCItemCompletion)completionHandler
{
    OCItemId *parent = [OCItemId idWithIdentifier:itemTemplate.parentItemIdentifier];
    NSString *name = itemTemplate.filename;
    return [self sendLocalChange:@{
        @"kind" : @"created",
        @"space" : parent.space,
        @"parentId" : parent.fileId,
        @"name" : name,
        @"type" : [itemTemplate.contentType conformsToType:UTTypeFolder] ? @"dir" : @"file",
        @"mayAlreadyExist" : (options & NSFileProviderCreateItemMayAlreadyExist) ? @YES : @NO,
    }
                      completion:^(NSFileProviderItem item, NSFileProviderItemFields pending, BOOL refetch, NSError *error) {
                          if (!OCIsFileProviderError(error, NSFileProviderErrorFilenameCollision)) {
                              completionHandler(item, pending, refetch, error);
                              return;
                          }
                          [self collisionErrorForName:name
                                             inParent:parent
                                             fallback:error
                                                reply:^(NSError *collision) { completionHandler(nil, 0, NO, collision); }];
                      }];
}

- (NSProgress *)modifyItem:(NSFileProviderItem)item
               baseVersion:(NSFileProviderItemVersion *)version
             changedFields:(NSFileProviderItemFields)changedFields
                  contents:(nullable NSURL *)newContents
                   options:(NSFileProviderModifyItemOptions)options
                   request:(NSFileProviderRequest *)request
         completionHandler:(OCItemCompletion)completionHandler
{
    OCItemId *itemId = [OCItemId idWithIdentifier:item.itemIdentifier];
    const BOOL toTrash = [item.parentItemIdentifier isEqualToString:NSFileProviderTrashContainerItemIdentifier];
    OCFileProviderItem *trashed = [_trash itemWithIdentifier:item.itemIdentifier];
    if (trashed) {
        if (toTrash || trashed.isDirectory) {
            completionHandler(trashed, 0, NO, nil);
            return [NSProgress progressWithTotalUnitCount:0];
        }
        return [self putBackItem:item completion:completionHandler];
    }
    if (toTrash) {
        if ([item.contentType conformsToType:UTTypeFolder]) {
            return [self trashItem:itemId keepLocalCopy:YES completion:completionHandler];
        }
        NSProgress *progress = [NSProgress progressWithTotalUnitCount:1];
        [_manager getUserVisibleURLForItemIdentifier:item.itemIdentifier
                                   completionHandler:^(NSURL *url, NSError *urlError) {
                                       struct stat info;
                                       const int result = url ? lstat(url.fileSystemRepresentation, &info) : -1;
                                       const BOOL dataless = result == 0 && (info.st_flags & SF_DATALESS) != 0;
                                       os_log(self->_log, "trash %{public}@ at %{public}@ stat %d errno %d dataless %d", itemId.identifier, url.path,
                                           result, result == 0 ? 0 : errno, dataless);
                                       [progress addChild:[self trashItem:itemId keepLocalCopy:!dataless completion:completionHandler] withPendingUnitCount:1];
                                   }];
        return progress;
    }
    OCItemId *parent = [OCItemId idWithIdentifier:item.parentItemIdentifier];
    const BOOL moved = (changedFields & (NSFileProviderItemFilename | NSFileProviderItemParentItemIdentifier)) != 0;
    const BOOL content = (changedFields & NSFileProviderItemContents) != 0;
    NSString *baseEtag = [[NSString alloc] initWithData:version.contentVersion encoding:NSUTF8StringEncoding] ?: @"";

    if (moved && ![parent.space isEqualToString:itemId.space]) {
        NSProgress *progress = [NSProgress progressWithTotalUnitCount:1];
        [self fetchItem:itemId
                  reply:^(OCFileProviderItem *current, NSError *error) {
                      completionHandler(current, 0, NO, error);
                      progress.completedUnitCount = 1;
                  }];
        return progress;
    }

    NSDictionary *modified = @{
        @"kind" : @"modified",
        @"space" : itemId.space,
        @"fileId" : itemId.fileId,
        @"content" : content ? @YES : @NO,
        @"baseEtag" : baseEtag,
    };
    if (!moved) {
        return [self sendLocalChange:modified completion:completionHandler];
    }
    NSDictionary *move = @{
        @"kind" : @"moved",
        @"space" : itemId.space,
        @"fileId" : itemId.fileId,
        @"parentId" : parent.fileId,
        @"name" : item.filename,
    };
    return [self sendLocalChange:move
                      completion:^(NSFileProviderItem movedItem, NSFileProviderItemFields pending, BOOL refetch, NSError *error) {
                          if (error || !content) {
                              completionHandler(movedItem, pending, refetch, error);
                              return;
                          }
                          [self sendLocalChange:modified completion:completionHandler];
                      }];
}

- (NSProgress *)putBackItem:(NSFileProviderItem)item completion:(OCItemCompletion)completionHandler
{
    OCItemId *parent = [OCItemId idWithIdentifier:item.parentItemIdentifier];
    NSFileProviderItemIdentifier oldIdentifier = item.itemIdentifier;
    return [self sendLocalChange:@{
        @"kind" : @"created",
        @"space" : parent.space,
        @"parentId" : parent.fileId,
        @"name" : item.filename,
        @"type" : [item.contentType conformsToType:UTTypeFolder] ? @"dir" : @"file",
        @"mayAlreadyExist" : @NO,
    }
                      completion:^(NSFileProviderItem created, NSFileProviderItemFields pending, BOOL refetch, NSError *error) {
                          if (error || !created) {
                              completionHandler(nil, 0, NO, error);
                              return;
                          }
                          os_log(self->_log, "put back %{public}@ as %{public}@", oldIdentifier, created.itemIdentifier);
                          [self->_trash removeItemWithIdentifier:oldIdentifier];
                          [self->_trash addReplacedIdentifier:oldIdentifier];
                          completionHandler([(OCFileProviderItem *)created itemWithIdentifier:oldIdentifier], 0, NO, nil);
                          [self->_manager signalEnumeratorForContainerItemIdentifier:NSFileProviderWorkingSetContainerItemIdentifier
                                                                   completionHandler:^(NSError *signalError) {}];
                      }];
}

- (NSProgress *)trashItem:(OCItemId *)itemId keepLocalCopy:(BOOL)keepLocalCopy completion:(OCItemCompletion)completionHandler
{
    NSProgress *progress = [NSProgress progressWithTotalUnitCount:1];
    [self fetchItem:itemId
              reply:^(OCFileProviderItem *current, NSError *error) {
                  if (!current) {
                      completionHandler(nil, 0, NO, error);
                      progress.completedUnitCount = 1;
                      return;
                  }
                  NSMutableDictionary *arguments = itemId.arguments.mutableCopy;
                  arguments[@"kind"] = @"removed";
                  [self sendLocalChange:arguments
                             completion:^(NSFileProviderItem removed, NSFileProviderItemFields fields, BOOL refetch, NSError *removeError) {
                                 progress.completedUnitCount = 1;
                                 if (OCIsFileProviderError(removeError, NSFileProviderErrorDeletionRejected)) {
                                     [self fetchItem:itemId
                                               reply:^(OCFileProviderItem *restored, NSError *itemError) { completionHandler(restored, 0, NO, restored ? nil : removeError); }];
                                     return;
                                 }
                                 if (removeError) {
                                     completionHandler(nil, 0, NO, removeError);
                                     return;
                                 }
                                 OCFileProviderItem *trashed = current.trashedItem;
                                 os_log(self->_log, "trashed %{public}@ keep local copy %d", trashed.itemIdentifier, keepLocalCopy);
                                 if (keepLocalCopy) {
                                     [self->_trash addItem:trashed];
                                 }
                                 completionHandler(trashed, 0, NO, nil);
                             }];
              }];
    return progress;
}

- (NSProgress *)deleteItemWithIdentifier:(NSFileProviderItemIdentifier)identifier
                             baseVersion:(NSFileProviderItemVersion *)version
                                 options:(NSFileProviderDeleteItemOptions)options
                                 request:(NSFileProviderRequest *)request
                       completionHandler:(void (^)(NSError *_Nullable))completionHandler
{
    if ([_trash removeItemWithIdentifier:identifier]) {
        completionHandler(nil);
        return [NSProgress progressWithTotalUnitCount:0];
    }
    OCItemId *itemId = [OCItemId idWithIdentifier:identifier];
    NSMutableDictionary *arguments = itemId.arguments.mutableCopy;
    arguments[@"kind"] = @"removed";
    return [self sendLocalChange:arguments
                      completion:^(NSFileProviderItem item, NSFileProviderItemFields fields, BOOL refetch, NSError *error) {
                          if (!OCIsFileProviderError(error, NSFileProviderErrorDeletionRejected)) {
                              completionHandler(error);
                              return;
                          }
                          [self fetchItem:itemId
                                    reply:^(OCFileProviderItem *current, NSError *itemError) {
                                        completionHandler(current ? [NSError fileProviderErrorForRejectedDeletionOfItem:current] : error);
                                    }];
                      }];
}

- (NSProgress *)performActionWithIdentifier:(NSFileProviderExtensionActionIdentifier)actionIdentifier
                     onItemsWithIdentifiers:(NSArray<NSFileProviderItemIdentifier> *)itemIdentifiers
                          completionHandler:(void (^)(NSError *_Nullable))completionHandler
{
    NSMutableArray *items = [NSMutableArray arrayWithCapacity:itemIdentifiers.count];
    for (NSFileProviderItemIdentifier identifier in itemIdentifiers) {
        [items addObject:[OCItemId idWithIdentifier:identifier].arguments];
    }
    return [self send:@"V2/VFS_RUN_ACTION"
            arguments:@{@"action" : actionIdentifier.pathExtension, @"items" : items}
                reply:^(NSDictionary *arguments, NSError *error) { completionHandler(error); }];
}

@end
