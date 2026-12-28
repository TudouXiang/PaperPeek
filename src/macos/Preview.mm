#import "Preview.h"
#import <AVFoundation/AVFoundation.h>
#import <QuartzCore/QuartzCore.h>

namespace {
CGRect local(peek::Rect global,peek::Rect parent) {
    auto r=peek::localBottomUp(global,parent);
    return CGRectMake(r.x,r.y,r.w,r.h);
}
CGImageRef sheet(const peek::Fold& f,peek::Rect band) {
    NSMutableData* data=[NSMutableData dataWithLength:size_t(band.w)*band.h*4];
    auto* dst=static_cast<uint32_t*>(data.mutableBytes);
    if(!dst) return nullptr;
    const int pieces=band.w*band.h>=170000 ? 4 : 1;
    dispatch_apply(pieces,dispatch_get_global_queue(QOS_CLASS_USER_INTERACTIVE,0),^(size_t index) {
        const int y0=int(index)*band.h/pieces,y1=int(index+1)*band.h/pieces;
        f.raster({band.x,band.y+y0,band.w,y1-y0},dst+y0*band.w,band.w);
    });
    auto space=CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    auto provider=CGDataProviderCreateWithCFData((__bridge CFDataRef)data);
    auto image=CGImageCreate(band.w,band.h,8,32,band.w*4,space,
       CGBitmapInfo(kCGBitmapByteOrder32Little)|CGBitmapInfo(kCGImageAlphaPremultipliedFirst),provider,nullptr,false,
       kCGRenderingIntentDefault);
    CGColorSpaceRelease(space);
    CGDataProviderRelease(provider);
    return image;
}
}

@interface PPSurface : NSPanel
@end
@implementation PPSurface
- (BOOL)canBecomeKeyWindow {return NO;}
- (BOOL)canBecomeMainWindow {return NO;}
@end

@implementation PPPreview {
    PPSurface* _panel;
    SCStream* _stream;
    AVSampleBufferDisplayLayer* _video;
    CAShapeLayer* _clip;
    CALayer* _paper;
    peek::Rect _front,_source;
    void (^_failure)(void);
    BOOL _ready;
}

- (void)showOver:(peek::Rect)front source:(SCWindow*)source
           frame:(peek::Rect)sourceFrame failure:(void (^)(void))failure {
    [self stop];
    _front=front;
    _source=sourceFrame;
    _failure=[failure copy];
    CGFloat top=NSMaxY(NSScreen.screens.firstObject.frame);
    NSRect frame=NSMakeRect(front.x,top-front.bottom(),front.w,front.h);
    _panel=[[PPSurface alloc] initWithContentRect:frame
          styleMask:NSWindowStyleMaskBorderless|NSWindowStyleMaskNonactivatingPanel
          backing:NSBackingStoreBuffered defer:NO];
    _panel.releasedWhenClosed=NO;
    _panel.opaque=NO;
    _panel.hasShadow=NO;
    _panel.backgroundColor=NSColor.clearColor;
    _panel.hidesOnDeactivate=NO;
    _panel.ignoresMouseEvents=YES;
    _panel.level=NSFloatingWindowLevel;
    _panel.collectionBehavior=NSWindowCollectionBehaviorFullScreenAuxiliary|
        NSWindowCollectionBehaviorCanJoinAllSpaces|NSWindowCollectionBehaviorIgnoresCycle;
    _panel.contentView.wantsLayer=YES;
    auto root=_panel.contentView.layer;
    root.masksToBounds=YES;
    _video=[AVSampleBufferDisplayLayer layer];
    _video.frame=local(sourceFrame,front);
    _video.videoGravity=AVLayerVideoGravityResize;
    _clip=[CAShapeLayer layer];
    _clip.frame=_video.bounds;
    _video.mask=_clip;
    [root addSublayer:_video];
    _paper=[CALayer layer];
    [root addSublayer:_paper];

    auto filter=[[SCContentFilter alloc] initWithDesktopIndependentWindow:source];
    auto config=[SCStreamConfiguration new];
    double scale=std::clamp(double(filter.pointPixelScale),1.,3.);
    config.width=NSUInteger(std::lround(sourceFrame.w*scale));
    config.height=NSUInteger(std::lround(sourceFrame.h*scale));
    config.pixelFormat=kCVPixelFormatType_32BGRA;
    config.queueDepth=3;
    config.minimumFrameInterval=CMTimeMake(1,60);
    config.capturesAudio=NO;
    config.showsCursor=NO;
    config.ignoreShadowsSingleWindow=YES;
    _stream=[[SCStream alloc] initWithFilter:filter configuration:config delegate:self];
    NSError* error=nil;
    if(![_stream addStreamOutput:self type:SCStreamOutputTypeScreen
            sampleHandlerQueue:dispatch_get_main_queue() error:&error]) {
        [self failed:_stream];
        return;
    }
    SCStream* started=_stream;
    __weak PPPreview* weakSelf=self;
    [_stream startCaptureWithCompletionHandler:^(NSError* e){
        if(e) dispatch_async(dispatch_get_main_queue(),^{ [weakSelf failed:started]; });
    }];
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW,2*NSEC_PER_SEC),dispatch_get_main_queue(),^{
        PPPreview* live=weakSelf;
        if(live && live->_stream==started && !live->_ready) [live failed:started];
    });
}

- (void)stream:(SCStream*)stream didOutputSampleBuffer:(CMSampleBufferRef)sample
        ofType:(SCStreamOutputType)type {
    if(stream!=_stream || type!=SCStreamOutputTypeScreen || !CMSampleBufferIsValid(sample)) return;
    NSArray* rows=(__bridge NSArray*)CMSampleBufferGetSampleAttachmentsArray(sample,false);
    NSDictionary* values=rows.firstObject;
    NSNumber* value=values[SCStreamFrameInfoStatus];
    if(!value) return;
    NSInteger status=value.integerValue;
    if(status==SCFrameStatusBlank || status==SCFrameStatusStopped || status==SCFrameStatusSuspended) {
        [self failed:stream];return;
    }
    if(status!=SCFrameStatusComplete || !CMSampleBufferGetImageBuffer(sample)) return;
    if(_video.status==AVQueuedSampleBufferRenderingStatusFailed) {[self failed:stream];return;}
    if(!_video.readyForMoreMediaData) return;
    auto attachments=CMSampleBufferGetSampleAttachmentsArray(sample,true);
    if(attachments && CFArrayGetCount(attachments)) {
        auto opts=(CFMutableDictionaryRef)CFArrayGetValueAtIndex(attachments,0);
        CFDictionarySetValue(opts,kCMSampleAttachmentKey_DisplayImmediately,kCFBooleanTrue);
    }
    [_video enqueueSampleBuffer:sample];
    if(!_ready) {
        _ready=YES;
        [_panel orderFrontRegardless];
    }
}

- (void)render:(const peek::Fold&)fold {
    if(!_panel) return;
    [CATransaction begin];
    [CATransaction setDisableActions:YES];
    CGMutablePathRef path=CGPathCreateMutable();
    bool start=true;
    for(auto p:fold.polygon(_source)) {
        if(start) CGPathMoveToPoint(path,nullptr,p.x-_source.x,_source.bottom()-p.y);
        else CGPathAddLineToPoint(path,nullptr,p.x-_source.x,_source.bottom()-p.y);
        start=false;
    }
    if(!start) CGPathCloseSubpath(path);
    _clip.path=path;
    CGPathRelease(path);
    int scale=std::clamp(int(std::lround(_panel.backingScaleFactor)),1,3);
    auto pixels=fold.pixels(scale);
    auto band=pixels.band();
    _paper.hidden=band.empty();
    if(!band.empty() && int64_t(band.w)*band.h<=32*1024*1024) {
        auto rect=peek::localBottomUp(band,pixels.area);
        _paper.frame=CGRectMake(double(rect.x)/scale,double(rect.y)/scale,
                               double(rect.w)/scale,double(rect.h)/scale);
        _paper.contentsScale=scale;
        auto cg=sheet(pixels,band);
        _paper.contents=(__bridge id)cg;
        if(cg) CGImageRelease(cg);
    }
    [CATransaction commit];
}

- (void)stream:(SCStream*)stream didStopWithError:(NSError*)error {
    (void)error;
    dispatch_async(dispatch_get_main_queue(),^{ [self failed:stream]; });
}
- (void)failed:(SCStream*)stream {
    if(stream!=_stream) return;
    auto callback=_failure;
    [self stop];
    if(callback) callback();
}
- (void)stop {
    SCStream* stream=_stream;
    _stream=nil;
    _failure=nil;
    _ready=NO;
    [_panel orderOut:nil];
    if(stream) {
        [stream removeStreamOutput:self type:SCStreamOutputTypeScreen error:nullptr];
        [stream stopCaptureWithCompletionHandler:^(NSError* error){(void)error;}];
    }
    [_video flushAndRemoveImage];
    _video=nil;
    _paper=nil;
    _clip=nil;
    [_panel close];
    _panel=nil;
}
@end
