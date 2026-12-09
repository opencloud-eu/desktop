// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: 2026 Hannah von Reth <h.vonreth@opencloud.eu>

#import "OCFileProviderItem.h"

#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>

static NSString *const IdSeparator = @"|";

@implementation OCItemId

+ (instancetype)idWithSpace:(NSString *)space fileId:(NSString *)fileId
{
    OCItemId *out = [[OCItemId alloc] init];
    out->_space = [space copy] ?: @"";
    out->_fileId = [fileId copy] ?: @"";
    return out;
}

+ (instancetype)idWithIdentifier:(NSFileProviderItemIdentifier)identifier
{
    if ([identifier isEqualToString:NSFileProviderRootContainerItemIdentifier]) {
        return [OCItemId idWithSpace:@"" fileId:@""];
    }
    NSRange separator = [identifier rangeOfString:IdSeparator];
    if (separator.location == NSNotFound) {
        return [OCItemId idWithSpace:identifier fileId:identifier];
    }
    return [OCItemId idWithSpace:[identifier substringToIndex:separator.location] fileId:[identifier substringFromIndex:NSMaxRange(separator)]];
}

- (NSFileProviderItemIdentifier)identifier
{
    if (_space.length == 0) {
        return NSFileProviderRootContainerItemIdentifier;
    }
    return [NSString stringWithFormat:@"%@%@%@", _space, IdSeparator, _fileId];
}

- (NSDictionary *)arguments
{
    return @{@"space" : _space, @"fileId" : _fileId};
}

@end

@implementation OCFileProviderItem {
    NSDictionary *_dictionary;
}

- (instancetype)initWithDictionary:(NSDictionary *)dictionary
{
    if (self = [super init]) {
        _dictionary = [dictionary copy];
    }
    return self;
}

+ (NSArray<OCFileProviderItem *> *)itemsFromArray:(NSArray *)array
{
    NSMutableArray *items = [NSMutableArray arrayWithCapacity:array.count];
    for (NSDictionary *dictionary in array) {
        if ([dictionary isKindOfClass:NSDictionary.class]) {
            [items addObject:[[OCFileProviderItem alloc] initWithDictionary:dictionary]];
        }
    }
    return items;
}

- (NSString *)space
{
    return _dictionary[@"space"] ?: @"";
}

- (NSDictionary *)dictionary
{
    return _dictionary;
}

- (instancetype)trashedItem
{
    NSMutableDictionary *dictionary = _dictionary.mutableCopy;
    dictionary[@"trashed"] = @YES;
    return [[OCFileProviderItem alloc] initWithDictionary:dictionary];
}

- (instancetype)itemWithIdentifier:(NSFileProviderItemIdentifier)identifier
{
    NSMutableDictionary *dictionary = _dictionary.mutableCopy;
    dictionary[@"identifier"] = identifier;
    return [[OCFileProviderItem alloc] initWithDictionary:dictionary];
}

- (BOOL)inTrash
{
    return [_dictionary[@"trashed"] boolValue];
}

- (BOOL)isDirectory
{
    return [_dictionary[@"type"] isEqualToString:@"dir"];
}

- (NSString *)permissions
{
    return _dictionary[@"permissions"] ?: @"";
}

- (NSFileProviderItemIdentifier)itemIdentifier
{
    NSString *identifier = _dictionary[@"identifier"];
    if (identifier.length > 0) {
        return identifier;
    }
    return [OCItemId idWithSpace:self.space fileId:_dictionary[@"fileId"]].identifier;
}

- (NSFileProviderItemIdentifier)parentItemIdentifier
{
    if (self.inTrash) {
        return NSFileProviderTrashContainerItemIdentifier;
    }
    NSString *parentId = _dictionary[@"parentId"];
    if (parentId.length == 0) {
        return NSFileProviderRootContainerItemIdentifier;
    }
    return [OCItemId idWithSpace:self.space fileId:parentId].identifier;
}

- (NSString *)filename
{
    NSString *name = _dictionary[@"name"];
    return name.length > 0 ? name : @"/";
}

- (UTType *)contentType
{
    if (self.isDirectory) {
        return UTTypeFolder;
    }
    return [UTType typeWithFilenameExtension:self.filename.pathExtension] ?: UTTypeData;
}

- (NSNumber *)documentSize
{
    return self.isDirectory ? nil : _dictionary[@"size"];
}

- (NSDate *)contentModificationDate
{
    NSNumber *mtime = _dictionary[@"mtime"];
    return mtime.longLongValue > 0 ? [NSDate dateWithTimeIntervalSince1970:mtime.doubleValue] : nil;
}

- (NSDate *)creationDate
{
    return self.contentModificationDate;
}

- (NSFileProviderItemVersion *)itemVersion
{
    NSString *etag = _dictionary[@"etag"] ?: @"";
    NSData *content = [(self.isDirectory ? @"dir" : etag) dataUsingEncoding:NSUTF8StringEncoding];
    NSString *metadata = [NSString stringWithFormat:@"%@|%@|%@|%@", etag, self.permissions, _dictionary[@"mtime"] ?: @"", _dictionary[@"actions"] ?: @""];
    return [[NSFileProviderItemVersion alloc] initWithContentVersion:content metadataVersion:[metadata dataUsingEncoding:NSUTF8StringEncoding]];
}

- (NSFileProviderItemCapabilities)capabilities
{
    if (self.inTrash) {
        if (self.isDirectory) {
            return NSFileProviderItemCapabilitiesAllowsReading | NSFileProviderItemCapabilitiesAllowsDeleting | NSFileProviderItemCapabilitiesAllowsContentEnumerating;
        }
        return NSFileProviderItemCapabilitiesAllowsReading | NSFileProviderItemCapabilitiesAllowsDeleting | NSFileProviderItemCapabilitiesAllowsReparenting;
    }
    NSString *permissions = self.permissions;
    BOOL (^has)(NSString *) = ^BOOL(NSString *letter) { return [permissions rangeOfString:letter].location != NSNotFound; };
    NSFileProviderItemCapabilities capabilities = NSFileProviderItemCapabilitiesAllowsReading | NSFileProviderItemCapabilitiesAllowsEvicting;
    if (self.isDirectory) {
        capabilities |= NSFileProviderItemCapabilitiesAllowsContentEnumerating;
        if (has(@"C") || has(@"K")) {
            capabilities |= NSFileProviderItemCapabilitiesAllowsAddingSubItems;
        }
    } else if (has(@"W")) {
        capabilities |= NSFileProviderItemCapabilitiesAllowsWriting;
    }
    if (has(@"D")) {
        capabilities |= NSFileProviderItemCapabilitiesAllowsDeleting | NSFileProviderItemCapabilitiesAllowsTrashing;
    }
    if (has(@"N")) {
        capabilities |= NSFileProviderItemCapabilitiesAllowsRenaming;
    }
    if (has(@"V")) {
        capabilities |= NSFileProviderItemCapabilitiesAllowsReparenting;
    }
    return capabilities;
}

- (NSDictionary *)userInfo
{
    NSMutableDictionary *userInfo = [NSMutableDictionary dictionary];
    for (NSString *action in _dictionary[@"actions"]) {
        userInfo[action] = @YES;
    }
    return userInfo;
}

- (BOOL)isShared
{
    return [_dictionary[@"isShared"] boolValue] || [_dictionary[@"sharedWithMe"] boolValue];
}

- (BOOL)isSharedByCurrentUser
{
    return [_dictionary[@"isShared"] boolValue] && ![_dictionary[@"sharedWithMe"] boolValue];
}

@end
