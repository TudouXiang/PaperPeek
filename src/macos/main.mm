#import "Desktop.h"
#import "Preview.h"
#import <ApplicationServices/ApplicationServices.h>
#include <chrono>

namespace {
constexpr UInt32 signature=0x5050454b; // PPEK
constexpr UInt32 escapeID=101;

double now() {
    return std::chrono::duration<double,std::milli>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
}
pid_t focusedApp() { return NSWorkspace.sharedWorkspace.frontmostApplication.processIdentifier; }
NSString* string(const std::string& value) {return [NSString stringWithUTF8String:value.c_str()];}
NSString* const defaultsKey=@"PaperPeekSettings";

UInt32 modifiers(const peek::Chord& chord) {
    return (chord.ctrl?controlKey:0)|(chord.alt?optionKey:0)|(chord.shift?shiftKey:0);
}
bool heldModifiers(const peek::Chord& chord) {
    auto flags=CGEventSourceFlagsState(kCGEventSourceStateCombinedSessionState);
    return (!chord.ctrl || (flags&kCGEventFlagMaskControl)) &&
           (!chord.alt || (flags&kCGEventFlagMaskAlternate)) &&
           (!chord.shift || (flags&kCGEventFlagMaskShift));
}
NSTextField* field(NSView* parent,NSString* name,NSString* value,int y) {
    NSTextField* label=[NSTextField labelWithString:name];
    label.frame=NSMakeRect(0,y+2,104,22);
    NSTextField* input=[NSTextField textFieldWithString:value];
    input.frame=NSMakeRect(108,y,252,26);
    [parent addSubview:label];
    [parent addSubview:input];
    return input;
}
}

@interface PPController : NSObject <NSApplicationDelegate,NSMenuDelegate>
- (void)shortcut:(UInt32)identifier pressed:(BOOL)pressed;
- (BOOL)mouse:(CGEventRef)event type:(CGEventType)type;
- (void)finishClick;
- (void)stop;
@end

static OSStatus hotkey(EventHandlerCallRef,EventRef event,void* context) {
    EventHotKeyID key{};
    if(GetEventParameter(event,kEventParamDirectObject,typeEventHotKeyID,nullptr,
                         sizeof(key),nullptr,&key)!=noErr || key.signature!=signature)
        return eventNotHandledErr;
    auto app=(__bridge PPController*)context;
    [app shortcut:key.id pressed:GetEventKind(event)==kEventHotKeyPressed];
    return noErr;
}
static CGEventRef mouseTap(CGEventTapProxy,CGEventType type,CGEventRef event,void* context) {
    auto app=(__bridge PPController*)context;
    if(type==kCGEventTapDisabledByTimeout || type==kCGEventTapDisabledByUserInput) {
        dispatch_async(dispatch_get_main_queue(),^{[app stop];});
        return event;
    }
    return [app mouse:event type:type]?nullptr:event;
}

@implementation PPController {
    NSStatusItem* _item;
    NSMenuItem* _status;
    PPPreview* _preview;
    NSTimer* _timer;
    CFMachPortRef _tap;
    CFRunLoopSourceRef _source;
    EventHandlerRef _handler;
    EventHotKeyRef _trigger,_escape;
    UInt32 _triggerID;
    peek::Settings _settings;
    peek::Session _session;
    peek::mac::Selection _selection;
    double _checkAt;
    uint64_t _generation;
    CGWindowID _window;
    peek::mac::Buttons _buttons;
    BOOL _dirty;
}

- (BOOL)apply:(const peek::Settings&)candidate {
    if(!_handler) return NO;
    if(!_trigger || candidate.chord!=_settings.chord) {
        auto code=peek::mac::keyCode(candidate.chord);
        if(!code) return NO;
        UInt32 next=_triggerID==1?2:1;
        EventHotKeyRef registered=nullptr;
        EventHotKeyID identifier{signature,next};
        if(RegisterEventHotKey(*code,modifiers(candidate.chord),identifier,GetApplicationEventTarget(),
                               0,&registered)!=noErr) return NO;
        if(_trigger) UnregisterEventHotKey(_trigger);
        _trigger=registered;
        _triggerID=next;
    }
    _settings=candidate;
    return YES;
}

- (void)applicationDidFinishLaunching:(NSNotification*)notification {
    (void)notification;
    _preview=[PPPreview new];
    _item=[NSStatusBar.systemStatusBar statusItemWithLength:NSVariableStatusItemLength];
    _item.button.image=[NSImage imageWithSystemSymbolName:@"doc.on.doc" accessibilityDescription:@"PaperPeek"];
    if(!_item.button.image) _item.button.title=@"PaperPeek";
    _item.button.toolTip=@"PaperPeek";
    NSMenu* menu=[NSMenu new];
    menu.delegate=self;
    _status=[menu addItemWithTitle:@"PaperPeek" action:nil keyEquivalent:@""];
    [menu addItemWithTitle:@"左键拖动卷边或预览区可调整范围" action:nil keyEquivalent:@""];
    [menu addItemWithTitle:@"中键或双指横滑固定，滚动翻层，Esc 恢复" action:nil keyEquivalent:@""];
    [menu addItem:[NSMenuItem separatorItem]];
    [menu addItemWithTitle:@"快捷键与设置…" action:@selector(settings:) keyEquivalent:@","].target=self;
    [menu addItemWithTitle:@"检查预览权限…" action:@selector(permissions:) keyEquivalent:@""].target=self;
    [menu addItem:[NSMenuItem separatorItem]];
    [menu addItemWithTitle:@"退出 PaperPeek" action:@selector(terminate:) keyEquivalent:@"q"].target=NSApp;
    _item.menu=menu;
    EventTypeSpec events[]={{kEventClassKeyboard,kEventHotKeyPressed},
                            {kEventClassKeyboard,kEventHotKeyReleased}};
    InstallApplicationEventHandler(hotkey,2,events,(__bridge void*)self,&_handler);
    NSString* stored=[NSUserDefaults.standardUserDefaults stringForKey:defaultsKey];
    auto cfg=peek::readSettings(stored?stored.UTF8String:"");
    if(cfg) _settings=*cfg;
    if(!cfg || ![self apply:_settings]) [self settings:nil];
    auto nc=NSWorkspace.sharedWorkspace.notificationCenter;
    [nc addObserver:self selector:@selector(reset:) name:NSWorkspaceActiveSpaceDidChangeNotification object:nil];
    [nc addObserver:self selector:@selector(reset:) name:NSWorkspaceWillSleepNotification object:nil];
    [nc addObserver:self selector:@selector(reset:) name:NSWorkspaceSessionDidResignActiveNotification object:nil];
    [NSNotificationCenter.defaultCenter addObserver:self selector:@selector(reset:)
         name:NSApplicationDidChangeScreenParametersNotification object:nil];
}
- (void)reset:(NSNotification*)notification { (void)notification; [self stop]; }
- (void)menuWillOpen:(NSMenu*)menu {
    (void)menu;
    [self stop];
    NSString* summary=@"快捷键未注册";
    if(_trigger) summary=(CGPreflightScreenCaptureAccess() && AXIsProcessTrusted()) ?
        string(_settings.chord.str()):@"需要预览权限";
    _status.title=[@"PaperPeek   ·   " stringByAppendingString:summary];
}

- (void)permissions:(id)sender {
    (void)sender;
    [self stop];
    [NSApp activate];
    NSAlert* info=[NSAlert new];
    info.messageText=@"预览权限";
    BOOL screen=CGPreflightScreenCaptureAccess(), access=AXIsProcessTrusted();
    info.informativeText=[NSString stringWithFormat:
        @"屏幕录制%@，用于显示下层窗口。\n辅助功能%@，用于拦截预览内的点击和滚轮。\n\n"
         "请在“系统设置 → 隐私与安全性”中授权，按系统提示重新打开 PaperPeek。"
         "待机不采集画面，预览不保存。",
        screen?@"已允许":@"未允许", access?@"已允许":@"未允许"];
    if(!screen || !access) [info addButtonWithTitle:@"请求未授予的权限"];
    [info addButtonWithTitle:@"关闭"];
    if([info runModal]!=NSAlertFirstButtonReturn || (screen && access)) return;
    if(!screen) CGRequestScreenCaptureAccess();
    if(!access) AXIsProcessTrustedWithOptions((__bridge CFDictionaryRef)
        @{(__bridge NSString*)kAXTrustedCheckOptionPrompt:@YES});
}

- (void)settings:(id)sender {
    (void)sender;
    [self stop];
    [NSApp activate];
    NSAlert* dialog=[NSAlert new];
    dialog.messageText=@"PaperPeek 设置";
    dialog.informativeText=_trigger ?
        @"按住组合键查看。Ctrl 对应 Control，Alt 对应 Option。排除应用时用英文逗号分隔 bundle ID。":
        @"无法注册快捷键。请选择可用的组合键。";
    auto view=[[NSView alloc] initWithFrame:NSMakeRect(0,0,360,116)];
    auto chord=field(view,@"快捷键",string(_settings.chord.str()),80);
    auto ms=field(view,@"恢复时长 (ms)",string(std::to_string(_settings.restoreMs)),44);
    auto excluded=field(view,@"排除应用",string(_settings.exclude),8);
    excluded.placeholderString=@"com.example.private";
    dialog.accessoryView=view;
    [dialog addButtonWithTitle:@"保存"];
    [dialog addButtonWithTitle:@"取消"];
    while([dialog runModal]==NSAlertFirstButtonReturn) {
        auto text=[NSString stringWithFormat:@"hotkey=%@\nrestore_ms=%@\nexclude=%@",
                    chord.stringValue,ms.stringValue,excluded.stringValue];
        auto candidate=peek::readSettings(text.UTF8String);
        if(!candidate) {
            dialog.informativeText=@"请输入 Ctrl 或 Alt 加字母、数字或功能键，时长需为 150 至 250 毫秒。";
            continue;
        }
        if(![self apply:*candidate]) {
            dialog.informativeText=@"快捷键已被占用或不受支持。请更换组合。";
            continue;
        }
        [NSUserDefaults.standardUserDefaults setObject:string(_settings.text()) forKey:defaultsKey];
        break;
    }
}

- (BOOL)enableInput {
    CGEventMask mask=CGEventMaskBit(kCGEventLeftMouseDown)|CGEventMaskBit(kCGEventLeftMouseUp)|
        CGEventMaskBit(kCGEventLeftMouseDragged)|CGEventMaskBit(kCGEventRightMouseDown)|
        CGEventMaskBit(kCGEventRightMouseUp)|CGEventMaskBit(kCGEventOtherMouseDown)|
        CGEventMaskBit(kCGEventOtherMouseUp)|CGEventMaskBit(kCGEventScrollWheel);
    _tap=CGEventTapCreate(kCGSessionEventTap,kCGHeadInsertEventTap,kCGEventTapOptionDefault,
                          mask,mouseTap,(__bridge void*)self);
    if(!_tap) return NO;
    _source=CFMachPortCreateRunLoopSource(kCFAllocatorDefault,_tap,0);
    if(!_source) return NO;
    CFRunLoopAddSource(CFRunLoopGetMain(),_source,kCFRunLoopCommonModes);
    CGEventTapEnable(_tap,true);
    EventHotKeyID identifier{signature,escapeID};
    return CGEventTapIsEnabled(_tap) && RegisterEventHotKey(kVK_Escape,0,identifier,
        GetApplicationEventTarget(),0,&_escape)==noErr;
}

- (BOOL)mouse:(CGEventRef)event type:(CGEventType)type {
    if(!event) return NO;
    auto location=CGEventGetLocation(event);
    peek::Point p{location.x,location.y};
    auto button=CGEventGetIntegerValueField(event,kCGMouseEventButtonNumber);
    if((type==kCGEventOtherMouseUp || type==kCGEventOtherMouseDown) && button!=2) return NO;
    if(type==kCGEventLeftMouseDragged) {
        auto result=_buttons.drag(_session,p);
        if(result.repaint) _dirty=YES;
        return result.consume;
    }
    if(type==kCGEventLeftMouseUp || type==kCGEventRightMouseUp || type==kCGEventOtherMouseUp) {
        auto result=_buttons.release(_session,type,p,now());
        if(!result.consume) return NO;
        if(result.repaint) _dirty=YES;
        if(!_session.active() && !_buttons.pending()) {
            // Perform teardown after returning from the event tap callback.
            const auto generation=_generation;
            dispatch_async(dispatch_get_main_queue(),^{
                if(self->_generation==generation) [self stop];
            });
        }
        return YES;
    }
    if(!_session.active()) return NO;
    const auto& fold=_session.fold();
    bool hit=fold.revealed(p) || (fold.ink(p)>>24)!=0;
    if(type==kCGEventScrollWheel) {
        bool continuous=CGEventGetIntegerValueField(event,kCGScrollWheelEventIsContinuous);
        auto amount=[&](CGEventField line,CGEventField points) {
            auto value=CGEventGetIntegerValueField(event,continuous?points:line);
            return continuous?int(std::clamp<int64_t>(value,-120,120)):
                   value>0?120:value<0?-120:0;
        };
        int x=amount(kCGScrollWheelEventDeltaAxis2,kCGScrollWheelEventPointDeltaAxis2);
        int y=amount(kCGScrollWheelEventDeltaAxis1,kCGScrollWheelEventPointDeltaAxis1);
        if(std::abs(x)>std::abs(y)) {
            if(CGEventGetIntegerValueField(event,kCGScrollWheelEventMomentumPhase)) return hit;
            auto response=_session.input(peek::Action::horizontal,p,hit,now(),x);
            if(response.repaint) _dirty=YES;
            return response.consume;
        }
        if(!_session.input(peek::Action::wheel,p,hit,now()).consume) return NO;
        if(y && _session.scroll(y,_selection.below.size())) _dirty=YES;
        return YES;
    }
    auto action=type==kCGEventLeftMouseDown?peek::Action::leftDown:
                type==kCGEventRightMouseDown?peek::Action::rightDown:peek::Action::middleDown;
    auto response=_buttons.press(_session,action,p,hit,now());
    if(response.repaint) _dirty=YES;
    return response.consume;
}

- (BOOL)valid {
    return _session.active() && CGPreflightScreenCaptureAccess() && AXIsProcessTrusted() &&
        peek::mac::valid(_selection,_session.index(),peek::mac::windows(_settings),focusedApp());
}
- (void)loadWindow {
    [_preview stop];
    const auto requested=_selection.below[_session.index()];
    _window=requested.id;
    const auto generation=++_generation;
    __weak PPController* weakSelf=self;
    [SCShareableContent getShareableContentExcludingDesktopWindows:YES onScreenWindowsOnly:YES
         completionHandler:^(SCShareableContent* content,NSError* error) {
        dispatch_async(dispatch_get_main_queue(),^{
            PPController* app=weakSelf;
            if(!app || app->_generation!=generation) return;
            if(error || !content || ![app valid]) { [app stop]; return; }
            if(app->_selection.below[app->_session.index()]!=requested) return;
            auto visible=peek::mac::visible(app->_selection,app->_session.index());
            NSMutableArray<SCWindow*>* sources=[NSMutableArray array];
            for(const auto& entry:visible) {
                SCWindow* source=nil;
                for(SCWindow* window in content.windows) {
                    if(window.windowID==entry.id && window.owningApplication.processID==entry.pid &&
                       window.isOnScreen) {source=window;break;}
                }
                if(!source) {[app stop];return;}
                [sources addObject:source];
            }
            if(!sources.count) {[app stop];return;}
            [app->_preview showOver:app->_selection.front.bounds sources:sources frames:visible failure:^{
                PPController* active=weakSelf;
                if(active && active->_generation==generation) [active stop];
            }];
            if(app->_generation==generation) [app->_preview render:app->_session.fold()];
        });
    }];
}
- (void)frame:(NSTimer*)timer {
    if(timer!=_timer) return;
    const double t=now();
    if(_session.held() && !heldModifiers(_settings.chord)) _session.release(t);
    if(_session.tick(t)) _dirty=YES;
    if(!_session.active()) {[self finishClick]; return;}
    const bool changed=_selection.below[_session.index()].id!=_window;
    if(t>=_checkAt || changed) {
        if(![self valid] || !CGEventTapIsEnabled(_tap)) { [self stop]; return; }
        _checkAt=t+100;
    }
    if(changed) [self loadWindow];
    if(_dirty) {
        [_preview render:_session.fold()];
        _dirty=NO;
    }
}

- (void)shortcut:(UInt32)identifier pressed:(BOOL)pressed {
    if(identifier==escapeID) {
        if(pressed) _session.dismiss(now());
        return;
    }
    if(identifier!=_triggerID) return;
    if(!pressed) {
        _session.release(now());
        return;
    }
    if(_session.active()) {
        if(_session.pinned()) _session.dismiss(now());
        return;
    }
    if(_buttons.pending()) return;
    [self stop];
    if(!CGPreflightScreenCaptureAccess() || !AXIsProcessTrusted()) {
        NSBeep();
        _item.button.toolTip=@"请在 PaperPeek 菜单中检查预览权限";
        return;
    }
    auto current=CGEventCreate(nullptr);
    if(!current) return;
    auto point=CGEventGetLocation(current);
    CFRelease(current);
    peek::Point p{point.x,point.y};
    auto result=peek::mac::select(peek::mac::windows(_settings),focusedApp(),p);
    if(!result) return;
    _selection=std::move(*result);
    if(![self enableInput]) { [self stop];return; }
    _item.button.toolTip=@"PaperPeek";
    _session.begin(_selection.front.bounds,p,1.,now()-1,_settings.restoreMs);
    _dirty=YES;
    _checkAt=now()+100.;
    _timer=[NSTimer timerWithTimeInterval:1./60. target:self selector:@selector(frame:)
                                 userInfo:nil repeats:YES];
    [NSRunLoop.mainRunLoop addTimer:_timer forMode:NSRunLoopCommonModes];
    [self loadWindow];
    [self frame:_timer];
}

- (void)stopPreview {
    ++_generation;
    [_timer invalidate];
    _timer=nil;
    _session.abort();
    [_preview stop];
    if(_escape) {UnregisterEventHotKey(_escape); _escape=nullptr;}
    _window=0;
    _selection={};
}
- (void)finishClick {
    if(!_buttons.pending()) { [self stop]; return; }
    [self stopPreview];
    // Never retain the tap indefinitely if a device is disconnected.
    const auto generation=_generation;
    __weak PPController* weakSelf=self;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW,10*NSEC_PER_SEC),dispatch_get_main_queue(),^{
        PPController* app=weakSelf;
        if(app && app->_generation==generation) [app stop];
    });
}
- (void)stop {
    [self stopPreview];
    if(_source) {
        CFRunLoopRemoveSource(CFRunLoopGetMain(),_source,kCFRunLoopCommonModes);
        CFRelease(_source);
        _source=nullptr;
    }
    if(_tap) {
        CFMachPortInvalidate(_tap);
        CFRelease(_tap);
        _tap=nullptr;
    }
    _buttons.clear();
}
- (void)applicationWillTerminate:(NSNotification*)notification {
    (void)notification;
    [self stop];
    if(_trigger) UnregisterEventHotKey(_trigger);
    if(_handler) RemoveEventHandler(_handler);
    [NSWorkspace.sharedWorkspace.notificationCenter removeObserver:self];
    [NSNotificationCenter.defaultCenter removeObserver:self];
    [NSStatusBar.systemStatusBar removeStatusItem:_item];
}
@end

int main(int argc,char** argv) {
    @autoreleasepool {
        if(argc==2 && std::string_view(argv[1])=="--self-check") {
            auto cfg=peek::readSettings(peek::Settings{}.text());
            PPPreview* preview=[PPPreview new];
            [preview stop];
            return cfg && peek::mac::keyCode(cfg->chord)==kVK_ANSI_P &&
                   NSClassFromString(@"SCStream") && preview ? 0 : 1;
        }
        auto app=NSApplication.sharedApplication;
        [app setActivationPolicy:NSApplicationActivationPolicyAccessory];
        __attribute__((objc_precise_lifetime)) PPController* controller=[PPController new];
        app.delegate=controller;
        [app run];
    }
    return 0;
}
