// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: Jocelyn Turcotte <jturcotte@woboq.com>


#import "SyncClientProxy.h"
#import <Cocoa/Cocoa.h>
#import <FinderSync/FinderSync.h>

@interface FinderSync : FIFinderSync <SyncClientProxyDelegate> {
    SyncClientProxy *_syncClientProxy;
    NSMutableSet *_registeredDirectories;
    NSString *_shareMenuTitle;
    NSMutableDictionary *_strings;
    NSMutableArray *_menuItems;
}

@end
