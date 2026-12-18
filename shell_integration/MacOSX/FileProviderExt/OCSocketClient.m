// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: 2026 Hannah von Reth <h.vonreth@opencloud.eu>

#import "OCSocketClient.h"

#import <FileProvider/FileProvider.h>
#import <os/log.h>

#include <errno.h>
#include <stdatomic.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

NSErrorDomain const OCSocketErrorDomain = @"eu.opencloud.socketapi";
NSString *const OCSocketErrorCodeKey = @"code";

static NSString *const HelloCommand = @"V2/VFS_HELLO";

@implementation OCSocketClient {
    NSString *_socketPath;
    NSInteger _protocolVersion;
    dispatch_queue_t _queue;
    os_log_t _log;
    int _fd;
    dispatch_source_t _readSource;
    NSMutableData *_buffer;
    NSMutableDictionary<NSString *, OCReplyHandler> *_pending;
    NSMutableArray<NSData *> *_queuedLines;
    BOOL _ready;
    _Atomic(uint64_t) _nextId;
}

- (instancetype)initWithSocketPath:(NSString *)socketPath protocolVersion:(NSInteger)protocolVersion
{
    if (self = [super init]) {
        _socketPath = [socketPath copy];
        _protocolVersion = protocolVersion;
        _queue = dispatch_queue_create("eu.opencloud.socketapi.client", DISPATCH_QUEUE_SERIAL);
        _log = os_log_create(NSBundle.mainBundle.bundleIdentifier.UTF8String, "socket");
        _fd = -1;
        _buffer = [NSMutableData data];
        _pending = [NSMutableDictionary dictionary];
        _queuedLines = [NSMutableArray array];
    }
    return self;
}

- (NSString *)socketPath
{
    return _socketPath;
}

- (void)dealloc
{
    [self disconnectWithReason:@"dealloc"];
}

+ (NSError *)unreachableError:(NSString *)reason
{
    return [NSError errorWithDomain:NSFileProviderErrorDomain code:NSFileProviderErrorServerUnreachable userInfo:@{NSLocalizedDescriptionKey : reason}];
}

- (NSString *)sendCommand:(NSString *)command arguments:(NSDictionary *)arguments handler:(OCReplyHandler)handler
{
    NSString *requestId = [NSString stringWithFormat:@"%llu", atomic_fetch_add(&_nextId, 1) + 1];
    dispatch_async(_queue, ^{
        if (![self connectIfNeeded]) {
            handler(nil, [OCSocketClient unreachableError:@"The OpenCloud desktop app is not running."]);
            return;
        }
        NSData *line = [self lineForCommand:command requestId:requestId arguments:arguments];
        if (!line) {
            handler(nil, [NSError errorWithDomain:NSCocoaErrorDomain code:NSPropertyListWriteInvalidError userInfo:nil]);
            return;
        }
        self->_pending[requestId] = handler;
        if (self->_ready) {
            [self writeLine:line];
        } else {
            [self->_queuedLines addObject:line];
        }
    });
    return requestId;
}

- (void)cancelRequest:(NSString *)requestId
{
    dispatch_async(_queue, ^{
        OCReplyHandler handler = self->_pending[requestId];
        if (handler) {
            [self->_pending removeObjectForKey:requestId];
            handler(nil, [NSError errorWithDomain:NSCocoaErrorDomain code:NSUserCancelledError userInfo:nil]);
        }
    });
}

- (void)invalidate
{
    dispatch_async(_queue, ^{ [self disconnectWithReason:@"invalidated"]; });
}

- (NSData *)lineForCommand:(NSString *)command requestId:(NSString *)requestId arguments:(NSDictionary *)arguments
{
    NSError *error;
    NSData *json = [NSJSONSerialization dataWithJSONObject:@{@"id" : requestId, @"arguments" : arguments} options:0 error:&error];
    if (!json) {
        os_log_error(_log, "failed to serialize %{public}@: %{public}@", command, error);
        return nil;
    }
    NSMutableData *line = [[command stringByAppendingString:@":"] dataUsingEncoding:NSUTF8StringEncoding].mutableCopy;
    [line appendData:json];
    [line appendBytes:"\n" length:1];
    return line;
}

- (BOOL)connectIfNeeded
{
    if (_fd >= 0) {
        return YES;
    }
    struct sockaddr_un addr = {};
    addr.sun_family = AF_UNIX;
    const char *path = _socketPath.fileSystemRepresentation;
    if (strlen(path) >= sizeof(addr.sun_path)) {
        os_log_error(_log, "socket path too long: %{public}@", _socketPath);
        return NO;
    }
    strlcpy(addr.sun_path, path, sizeof(addr.sun_path));

    int fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd < 0) {
        os_log_error(_log, "socket() failed: %{public}s", strerror(errno));
        return NO;
    }
    int on = 1;
    setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &on, sizeof(on));
    if (connect(fd, (struct sockaddr *)&addr, sizeof(addr)) != 0) {
        os_log_error(_log, "connect(%{public}@) failed: %{public}s", _socketPath, strerror(errno));
        close(fd);
        return NO;
    }
    os_log_info(_log, "connected to %{public}@", _socketPath);
    _fd = fd;
    _ready = NO;
    [_buffer setLength:0];

    _readSource = dispatch_source_create(DISPATCH_SOURCE_TYPE_READ, (uintptr_t)fd, 0, _queue);
    __weak OCSocketClient *weakSelf = self;
    dispatch_source_set_event_handler(_readSource, ^{ [weakSelf readAvailable]; });
    dispatch_source_set_cancel_handler(_readSource, ^{ close(fd); });
    dispatch_resume(_readSource);

    NSString *helloId = [NSString stringWithFormat:@"%llu", atomic_fetch_add(&_nextId, 1) + 1];
    _pending[helloId] = ^BOOL(NSDictionary *arguments, NSError *error) {
        OCSocketClient *strongSelf = weakSelf;
        if (!strongSelf || error) {
            return NO;
        }
        [strongSelf handleHello:arguments];
        return NO;
    };
    [self writeLine:[self lineForCommand:HelloCommand requestId:helloId arguments:@{@"protocolVersion" : @(_protocolVersion)}]];
    return YES;
}

- (void)handleHello:(NSDictionary *)arguments
{
    NSInteger remoteVersion = [arguments[@"protocolVersion"] integerValue];
    if (remoteVersion != _protocolVersion) {
        os_log_error(_log, "protocol mismatch: app %ld, extension %ld", (long)remoteVersion, (long)_protocolVersion);
        [self disconnectWithReason:@"The OpenCloud desktop app uses a different protocol version."];
        return;
    }
    os_log_info(_log, "handshake done, protocol %ld", (long)remoteVersion);
    _ready = YES;
    for (NSData *line in _queuedLines) {
        [self writeLine:line];
    }
    [_queuedLines removeAllObjects];
}

- (void)writeLine:(NSData *)line
{
    const char *bytes = line.bytes;
    size_t remaining = line.length;
    while (remaining > 0 && _fd >= 0) {
        ssize_t written = write(_fd, bytes, remaining);
        if (written < 0) {
            if (errno == EINTR) {
                continue;
            }
            os_log_error(_log, "write failed: %{public}s", strerror(errno));
            [self disconnectWithReason:@"The connection to the OpenCloud desktop app was lost."];
            return;
        }
        bytes += written;
        remaining -= (size_t)written;
    }
}

- (void)readAvailable
{
    char chunk[65536];
    ssize_t count = read(_fd, chunk, sizeof(chunk));
    if (count <= 0) {
        if (count < 0 && errno == EINTR) {
            return;
        }
        [self disconnectWithReason:@"The connection to the OpenCloud desktop app was closed."];
        return;
    }
    [_buffer appendBytes:chunk length:(NSUInteger)count];
    while (_fd >= 0) {
        NSRange newline = [_buffer rangeOfData:[NSData dataWithBytes:"\n" length:1] options:0 range:NSMakeRange(0, _buffer.length)];
        if (newline.location == NSNotFound) {
            break;
        }
        NSData *line = [_buffer subdataWithRange:NSMakeRange(0, newline.location)];
        [_buffer replaceBytesInRange:NSMakeRange(0, newline.location + 1) withBytes:NULL length:0];
        [self handleLine:line];
    }
}

- (void)handleLine:(NSData *)lineData
{
    NSString *line = [[NSString alloc] initWithData:lineData encoding:NSUTF8StringEncoding];
    NSRange colon = [line rangeOfString:@":"];
    if (!line || colon.location == NSNotFound) {
        return;
    }
    NSString *command = [line substringToIndex:colon.location];
    if (![command hasPrefix:@"V2/"] || ![command hasSuffix:@"_RESULT"]) {
        return;
    }
    NSData *json = [[line substringFromIndex:colon.location + 1] dataUsingEncoding:NSUTF8StringEncoding];
    NSDictionary *message = [NSJSONSerialization JSONObjectWithData:json options:0 error:nil];
    if (![message isKindOfClass:NSDictionary.class]) {
        os_log_error(_log, "invalid reply: %{public}@", line);
        return;
    }
    NSString *requestId = message[@"id"];
    OCReplyHandler handler = requestId ? _pending[requestId] : nil;
    if (!handler) {
        return;
    }
    if (message[@"warning"]) {
        os_log_info(_log, "%{public}@ warning: %{public}@", command, message[@"warning"]);
    }
    NSDictionary *arguments = message[@"arguments"];
    NSError *error;
    if (arguments[@"error"]) {
        error = [NSError errorWithDomain:OCSocketErrorDomain
                                    code:1
                                userInfo:@{
                                    NSLocalizedDescriptionKey : arguments[@"error"],
                                    OCSocketErrorCodeKey : arguments[@"code"] ?: @"",
                                }];
        arguments = nil;
    }
    if (!handler(arguments, error)) {
        [_pending removeObjectForKey:requestId];
    }
}

- (void)disconnectWithReason:(NSString *)reason
{
    if (_fd >= 0) {
        os_log_info(_log, "disconnect: %{public}@", reason);
        dispatch_source_cancel(_readSource);
        _readSource = nil;
        _fd = -1;
    }
    _ready = NO;
    [_queuedLines removeAllObjects];
    NSDictionary<NSString *, OCReplyHandler> *pending = _pending.copy;
    [_pending removeAllObjects];
    NSError *error = [OCSocketClient unreachableError:reason];
    for (OCReplyHandler handler in pending.allValues) {
        handler(nil, error);
    }
}

@end
