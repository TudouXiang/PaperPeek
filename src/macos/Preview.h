#pragma once
#import <Cocoa/Cocoa.h>
#import <ScreenCaptureKit/ScreenCaptureKit.h>
#include "Desktop.h"

@interface PPPreview : NSObject <SCStreamDelegate, SCStreamOutput>
- (void)showOver:(peek::Rect)front sources:(NSArray<SCWindow*>*)sources
          frames:(const std::vector<peek::mac::Entry>&)frames failure:(void (^)(void))failure;
- (void)render:(const peek::Fold&)fold;
- (void)stop;
@end
