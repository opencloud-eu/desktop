// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: 2026 Hannah von Reth <h.vonreth@opencloud.eu>

#import "OCHydration.h"

#import "OCErrors.h"
#import "OCFileProviderItem.h"
#import "OCSocketClient.h"

#import <os/log.h>

#include <errno.h>
#include <fcntl.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

static const char StreamMarker[] = "VFS_STREAM_BEGIN\n";

@implementation OCHydration {
    dispatch_queue_t _queue;
    os_log_t _log;
    OCItemId *_itemId;
    NSString *_account;
    OCSocketClient *_client;
    NSURL *_targetURL;
    OCHydrationCompletion _completion;
    NSProgress *_progress;
    NSString *_requestId;
    int _streamFd;
    BOOL _streamStarted;
    BOOL _streamFinished;
    NSError *_streamError;
    int64_t _received;
    BOOL _replyFinished;
    NSDictionary *_item;
    NSError *_replyError;
    BOOL _completed;
    BOOL _cancelled;
}

+ (NSProgress *)hydrateItem:(OCItemId *)itemId
                    account:(NSString *)account
                     client:(OCSocketClient *)client
                  targetURL:(NSURL *)targetURL
                 completion:(OCHydrationCompletion)completion
{
    OCHydration *hydration = [[OCHydration alloc] init];
    hydration->_queue = dispatch_queue_create("eu.opencloud.hydration", DISPATCH_QUEUE_SERIAL);
    hydration->_log = os_log_create(NSBundle.mainBundle.bundleIdentifier.UTF8String, "hydration");
    hydration->_itemId = itemId;
    hydration->_account = [account copy];
    hydration->_client = client;
    hydration->_targetURL = targetURL;
    hydration->_completion = [completion copy];
    hydration->_streamFd = -1;
    hydration->_progress = [NSProgress progressWithTotalUnitCount:1];
    [hydration start];
    return hydration->_progress;
}

- (void)start
{
    _progress.cancellationHandler = ^{ dispatch_async(self->_queue, ^{ [self cancel]; }); };
    NSMutableDictionary *arguments = _itemId.arguments.mutableCopy;
    arguments[@"account"] = _account;
    arguments[@"stream"] = @YES;
    _requestId = [_client sendCommand:@"V2/VFS_HYDRATE_FILE"
                            arguments:arguments
                              handler:^BOOL(NSDictionary *reply, NSError *error) {
                                  const BOOL streamStarts = !error && reply[@"token"] != nil;
                                  dispatch_async(self->_queue, ^{ [self handleReply:reply error:error]; });
                                  return streamStarts;
                              }];
}

- (void)handleReply:(NSDictionary *)arguments error:(NSError *)error
{
    if (_completed) {
        return;
    }
    if (error) {
        _replyFinished = YES;
        _replyError = OCFileProviderError(error);
        [self finishIfDone];
        return;
    }
    if (arguments[@"token"]) {
        NSNumber *size = arguments[@"item"][@"size"];
        _progress.totalUnitCount = MAX(size.longLongValue, 1);
        [self openStreamWithToken:arguments[@"token"]];
        return;
    }
    _replyFinished = YES;
    _item = arguments[@"item"];
    if (![arguments[@"status"] isEqualToString:@"OK"] || ![_item isKindOfClass:NSDictionary.class]) {
        _replyError = OCCannotSynchronizeError(arguments[@"error"] ?: @"The download failed.");
    }
    [self finishIfDone];
}

static BOOL writeAll(int fd, const char *data, size_t length)
{
    while (length > 0) {
        ssize_t written = write(fd, data, length);
        if (written < 0) {
            if (errno == EINTR) {
                continue;
            }
            return NO;
        }
        data += written;
        length -= (size_t)written;
    }
    return YES;
}

static ssize_t markerEnd(const char *data, size_t length)
{
    const size_t markerLength = sizeof(StreamMarker) - 1;
    size_t lineStart = 0;
    while (lineStart + markerLength <= length) {
        if (memcmp(data + lineStart, StreamMarker, markerLength) == 0) {
            return (ssize_t)(lineStart + markerLength);
        }
        const char *newline = memchr(data + lineStart, '\n', length - lineStart);
        if (!newline) {
            break;
        }
        lineStart = (size_t)(newline - data) + 1;
    }
    return -1;
}

- (NSError *)receiveFromSocket:(int)fd intoFile:(int)out received:(int64_t *)received
{
    static const size_t chunkSize = 256 * 1024;
    NSMutableData *preamble = [NSMutableData data];
    BOOL streaming = NO;
    char *buffer = malloc(chunkSize);
    NSError *error;
    for (;;) {
        ssize_t count = read(fd, buffer, chunkSize);
        if (count == 0) {
            break;
        }
        if (count < 0) {
            if (errno == EINTR) {
                continue;
            }
            error = [NSError errorWithDomain:NSPOSIXErrorDomain code:errno userInfo:nil];
            break;
        }
        const char *data = buffer;
        size_t length = (size_t)count;
        if (!streaming) {
            [preamble appendBytes:buffer length:length];
            ssize_t end = markerEnd(preamble.bytes, preamble.length);
            if (end < 0) {
                continue;
            }
            streaming = YES;
            data = (const char *)preamble.bytes + end;
            length = preamble.length - (size_t)end;
        }
        if (!writeAll(out, data, length)) {
            error = [NSError errorWithDomain:NSPOSIXErrorDomain code:errno userInfo:nil];
            break;
        }
        *received += (int64_t)length;
        _progress.completedUnitCount = *received;
    }
    free(buffer);
    if (!error && !streaming) {
        error = OCCannotSynchronizeError(@"The desktop app did not start the download.");
    }
    return error;
}

- (void)openStreamWithToken:(NSString *)token
{
    _streamStarted = YES;
    NSString *socketPath = _client.socketPath;
    NSURL *targetURL = _targetURL;
    os_log_t log = _log;
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        NSError *error;
        int64_t received = 0;
        struct sockaddr_un addr = {};
        addr.sun_family = AF_UNIX;
        strlcpy(addr.sun_path, socketPath.fileSystemRepresentation, sizeof(addr.sun_path));
        int fd = socket(AF_UNIX, SOCK_STREAM, 0);
        if (fd >= 0) {
            int on = 1;
            setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &on, sizeof(on));
        }
        if (fd < 0 || connect(fd, (struct sockaddr *)&addr, sizeof(addr)) != 0) {
            os_log_error(log, "stream connect failed: %{public}s", strerror(errno));
            error = [NSError errorWithDomain:NSFileProviderErrorDomain code:NSFileProviderErrorServerUnreachable userInfo:nil];
        } else {
            __block BOOL aborted = NO;
            dispatch_sync(self->_queue, ^{
                aborted = self->_completed;
                self->_streamFd = fd;
            });
            NSData *tokenLine = [[NSString stringWithFormat:@"VFS_STREAM:%@\n", token] dataUsingEncoding:NSUTF8StringEncoding];
            int out = aborted ? -1 : open(targetURL.fileSystemRepresentation, O_WRONLY | O_CREAT | O_TRUNC, 0600);
            if (aborted) {
                error = OCCancelledError();
            } else if (out < 0 || !writeAll(fd, tokenLine.bytes, tokenLine.length)) {
                error = [NSError errorWithDomain:NSPOSIXErrorDomain code:errno userInfo:nil];
            } else {
                error = [self receiveFromSocket:fd intoFile:out received:&received];
            }
            if (out >= 0) {
                close(out);
            }
        }
        if (fd >= 0) {
            close(fd);
        }
        os_log_info(log, "stream finished, %lld bytes", received);
        dispatch_async(self->_queue, ^{
            self->_streamFd = -1;
            self->_streamFinished = YES;
            self->_streamError = error;
            self->_received = received;
            [self finishIfDone];
        });
    });
}

- (void)finishIfDone
{
    if (_completed) {
        return;
    }
    if (_cancelled) {
        [self closeStream];
        [self completeWithItem:nil error:OCCancelledError()];
        return;
    }
    if (_replyError) {
        [self closeStream];
        [self completeWithItem:nil error:_replyError];
        return;
    }
    if (!_replyFinished || (_streamStarted && !_streamFinished)) {
        return;
    }
    if (!_streamStarted) {
        [self completeWithItem:nil error:OCCannotSynchronizeError(@"The desktop app did not start the download.")];
        return;
    }
    if (_streamError) {
        [self completeWithItem:nil error:_streamError];
        return;
    }
    OCFileProviderItem *item = [[OCFileProviderItem alloc] initWithDictionary:_item];
    if (item.documentSize && item.documentSize.longLongValue != _received) {
        [self completeWithItem:nil error:OCCannotSynchronizeError(@"The download was incomplete.")];
        return;
    }
    [self completeWithItem:item error:nil];
}

- (void)completeWithItem:(OCFileProviderItem *)item error:(NSError *)error
{
    _completed = YES;
    if (error) {
        os_log_error(_log, "hydration of %{public}@ failed: %{public}@", _itemId.identifier, error);
        [NSFileManager.defaultManager removeItemAtURL:_targetURL error:nil];
    }
    OCHydrationCompletion completion = _completion;
    _completion = nil;
    _progress.completedUnitCount = _progress.totalUnitCount;
    completion(error ? nil : _targetURL, item, error);
}

- (void)closeStream
{
    if (_streamFd >= 0) {
        shutdown(_streamFd, SHUT_RDWR);
    }
}

- (void)cancel
{
    if (_completed) {
        return;
    }
    _cancelled = YES;
    [_client cancelRequest:_requestId];
    [self finishIfDone];
}

@end
