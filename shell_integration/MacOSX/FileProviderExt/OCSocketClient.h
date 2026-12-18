// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: 2026 Hannah von Reth <h.vonreth@opencloud.eu>

#import <Foundation/Foundation.h>

NS_ASSUME_NONNULL_BEGIN

extern NSErrorDomain const OCSocketErrorDomain;
extern NSString *const OCSocketErrorCodeKey;

typedef BOOL (^OCReplyHandler)(NSDictionary *_Nullable arguments, NSError *_Nullable error);

@interface OCSocketClient : NSObject

- (instancetype)initWithSocketPath:(NSString *)socketPath protocolVersion:(NSInteger)protocolVersion;

@property (readonly, copy) NSString *socketPath;

- (NSString *)sendCommand:(NSString *)command arguments:(NSDictionary *)arguments handler:(OCReplyHandler)handler;

- (void)cancelRequest:(NSString *)requestId;

- (void)invalidate;

@end

NS_ASSUME_NONNULL_END
