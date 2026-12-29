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

@interface PPSource : NSObject
@property(nonatomic,strong) SCStream* stream;
@property(nonatomic,strong) AVSampleBufferDisplayLayer* video;
@property(nonatomic) BOOL ready;
@end
@implementation PPSource
@end

@implementation PPPreview {
    PPSurface* _panel;
    NSMutableArray<PPSource*>* _sources;
    CALayer* _content;
    CAShapeLayer* _clip;
    CALayer* _paper;
    peek::Rect _front;
    void (^_failure)(void);
    NSUInteger _waiting;
}

- (void)showOver:(peek::Rect)front sources:(NSArray<SCWindow*>*)sources
          frames:(const std::vector<peek::mac::Entry>&)frames failure:(void (^)(void))failure {
    [self stop];
    if(!sources.count || sources.count!=frames.size()) {failure();return;}
    _front=front;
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
    _content=[CALayer layer];
    _content.frame=root.bounds;
    _content.backgroundColor=NSColor.windowBackgroundColor.CGColor;
    _clip=[CAShapeLayer layer];
    _clip.frame=_content.bounds;
    _content.mask=_clip;
    [root addSublayer:_content];
    _paper=[CALayer layer];
    [root addSublayer:_paper];

    // Never capture the display. Stack only the window streams that can
    // contribute pixels, back to front, under one moving crease mask.
    _sources=[NSMutableArray array];
    _waiting=sources.count;
    for(NSUInteger i=sources.count;i>0;--i) {
        if(![self addSource:sources[i-1] frame:frames[i-1].bounds]) return;
    }
}

- (PPSource*)sourceFor:(SCStream*)stream {
    for(PPSource* source in _sources) if(source.stream==stream) return source;
    return nil;
}

- (BOOL)addSource:(SCWindow*)source frame:(peek::Rect)sourceFrame {
    PPSource* item=[PPSource new];
    item.video=[AVSampleBufferDisplayLayer layer];
    item.video.frame=local(sourceFrame,_front);
    item.video.videoGravity=AVLayerVideoGravityResize;
    [_content addSublayer:item.video];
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
    SCStream* started=[[SCStream alloc] initWithFilter:filter configuration:config delegate:self];
    item.stream=started;
    [_sources addObject:item];
    NSError* error=nil;
    if(![started addStreamOutput:self type:SCStreamOutputTypeScreen
            sampleHandlerQueue:dispatch_get_main_queue() error:&error]) {
        [self failed:started];
        return NO;
    }
    __weak PPPreview* weakSelf=self;
    [started startCaptureWithCompletionHandler:^(NSError* e){
        if(e) dispatch_async(dispatch_get_main_queue(),^{ [weakSelf failed:started]; });
    }];
    __weak SCStream* weakStream=started;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW,2*NSEC_PER_SEC),dispatch_get_main_queue(),^{
        PPPreview* live=weakSelf;
        PPSource* current=[live sourceFor:weakStream];
        if(current && !current.ready) [live failed:current.stream];
    });
    return YES;
}

- (void)stream:(SCStream*)stream didOutputSampleBuffer:(CMSampleBufferRef)sample
        ofType:(SCStreamOutputType)type {
    PPSource* item=[self sourceFor:stream];
    if(!item || type!=SCStreamOutputTypeScreen || !CMSampleBufferIsValid(sample)) return;
    NSArray* rows=(__bridge NSArray*)CMSampleBufferGetSampleAttachmentsArray(sample,false);
    NSDictionary* values=rows.firstObject;
    NSNumber* value=values[SCStreamFrameInfoStatus];
    if(!value) return;
    NSInteger status=value.integerValue;
    if(status==SCFrameStatusBlank || status==SCFrameStatusStopped || status==SCFrameStatusSuspended) {
        [self failed:stream];return;
    }
    if(status!=SCFrameStatusComplete || !CMSampleBufferGetImageBuffer(sample)) return;
    if(item.video.status==AVQueuedSampleBufferRenderingStatusFailed) {[self failed:stream];return;}
    if(!item.video.readyForMoreMediaData) return;
    auto attachments=CMSampleBufferGetSampleAttachmentsArray(sample,true);
    if(attachments && CFArrayGetCount(attachments)) {
        auto opts=(CFMutableDictionaryRef)CFArrayGetValueAtIndex(attachments,0);
        CFDictionarySetValue(opts,kCMSampleAttachmentKey_DisplayImmediately,kCFBooleanTrue);
    }
    [item.video enqueueSampleBuffer:sample];
    if(!item.ready) {
        item.ready=YES;
        if(--_waiting==0) [_panel orderFrontRegardless];
    }
}

- (void)render:(const peek::Fold&)fold {
    if(!_panel) return;
    [CATransaction begin];
    [CATransaction setDisableActions:YES];
    CGMutablePathRef path=CGPathCreateMutable();
    bool start=true;
    for(auto p:fold.polygon(_front)) {
        if(start) CGPathMoveToPoint(path,nullptr,p.x-_front.x,_front.bottom()-p.y);
        else CGPathAddLineToPoint(path,nullptr,p.x-_front.x,_front.bottom()-p.y);
        start=false;
    }
    if(!start) CGPathCloseSubpath(path);
    _clip.path=path;
    CGPathRelease(path);
    int scale=std::clamp(int(std::lround(_panel.backingScaleFactor)),1,3);
    auto pixels=fold.pixels(scale);
    auto band=pixels.band();
    _paper.hidden=band.empty() || int64_t(band.w)*band.h>32*1024*1024;
    if(!_paper.hidden) {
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
    if(![self sourceFor:stream]) return;
    auto callback=_failure;
    [self stop];
    if(callback) callback();
}
- (void)stop {
    auto previous=_sources;
    _sources=nil;
    _failure=nil;
    _waiting=0;
    [_panel orderOut:nil];
    for(PPSource* item in previous) {
        [item.stream removeStreamOutput:self type:SCStreamOutputTypeScreen error:nullptr];
        [item.stream stopCaptureWithCompletionHandler:^(NSError* error){(void)error;}];
        [item.video flushAndRemoveImage];
    }
    _content=nil;
    _paper=nil;
    _clip=nil;
    [_panel close];
    _panel=nil;
}
@end
