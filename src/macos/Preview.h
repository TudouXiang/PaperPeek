#pragma once
#import <Cocoa/Cocoa.h>
#import <ScreenCaptureKit/ScreenCaptureKit.h>
#include "peek.hpp"

@interface PPPreview : NSObject <SCStreamDelegate, SCStreamOutput>
- (void)showOver:(peek::Rect)front source:(SCWindow*)source
           frame:(peek::Rect)sourceFrame failure:(void (^)(void))failure;
- (void)render:(const peek::Fold&)fold;
- (void)stop;
@end
