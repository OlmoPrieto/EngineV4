#include <TargetConditionals.h>
#if defined(__APPLE__) && TARGET_OS_IPHONE

#import <QuartzCore/QuartzCore.h>
#import <UIKit/UIKit.h>

#include "IOSPlatform.h"
#include "render/Window.h"

#include <cmath>
#include <cstdint>
#include <unistd.h>

namespace
{
  enginev4::ios::InitCallback s_pfncInit = nullptr;
  enginev4::ios::StepCallback s_pfncStep = nullptr;
  enginev4::ios::ShutdownCallback s_pfncShutdown = nullptr;
  bool s_bInitialized = false;
  bool s_bShutdownDone = false;

  void ShutdownIOSGameIfNeeded()
  {
    if (s_bInitialized && !s_bShutdownDone)
    {
      s_bShutdownDone = true;
      if (s_pfncShutdown)
        s_pfncShutdown();
    }
    render::SetIOSMetalView(nullptr);
  }
} // namespace

// Minimal UIView host backed by CAMetalLayer so MetalDevice.mm can render directly on iOS.
@interface EngineV4IOSMetalView : UIView
- (void)updateDrawableSize;
@end

@implementation EngineV4IOSMetalView

+ (Class)layerClass
{
  return [CAMetalLayer class];
}

- (instancetype)initWithFrame:(CGRect)oFrame
{
  self = [super initWithFrame:oFrame];
  if (self)
  {
    self.opaque = YES;
    self.backgroundColor = [UIColor blackColor];
    self.multipleTouchEnabled = YES;
    self.autoresizingMask = UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight;
    [self updateDrawableSize];
  }
  return self;
}

- (void)didMoveToWindow
{
  [super didMoveToWindow];
  [self updateDrawableSize];
}

- (void)layoutSubviews
{
  [super layoutSubviews];
  [self updateDrawableSize];
}

- (void)updateDrawableSize
{
  CAMetalLayer *pLayer = (CAMetalLayer *)self.layer;
  if (!pLayer)
    return;
  CGFloat fScale = 1.0;
  if (self.window && self.window.windowScene)
    fScale = self.window.windowScene.screen.nativeScale;
  else if (self.traitCollection.displayScale > 0.0)
    fScale = self.traitCollection.displayScale;
  if (fScale <= 0.0)
    fScale = 1.0;
  self.contentScaleFactor = fScale;
  pLayer.contentsScale = fScale;
  const CGSize oBounds = self.bounds.size;
  const CGSize oDrawableSize =
      CGSizeMake(std::floor(oBounds.width * fScale + 0.5), std::floor(oBounds.height * fScale + 0.5));
  if (pLayer.drawableSize.width != oDrawableSize.width || pLayer.drawableSize.height != oDrawableSize.height)
    pLayer.drawableSize = oDrawableSize;
}

- (void)forwardTouches:(NSSet<UITouch *> *)pTouches phase:(render::TouchPhase)ePhase
{
  for (UITouch *pTouch in pTouches)
  {
    const CGPoint oLoc = [pTouch locationInView:self];
    const std::int64_t iId = static_cast<std::int64_t>(reinterpret_cast<std::uintptr_t>((__bridge void *)pTouch));
    render::PushIOSTouchEvent(iId, {(float)oLoc.x, (float)oLoc.y}, ePhase);
  }
}

- (void)touchesBegan:(NSSet<UITouch *> *)pTouches withEvent:(UIEvent *)pEvent
{
  (void)pEvent;
  [self forwardTouches:pTouches phase:render::TouchPhase::Began];
}

- (void)touchesMoved:(NSSet<UITouch *> *)pTouches withEvent:(UIEvent *)pEvent
{
  (void)pEvent;
  [self forwardTouches:pTouches phase:render::TouchPhase::Moved];
}

- (void)touchesEnded:(NSSet<UITouch *> *)pTouches withEvent:(UIEvent *)pEvent
{
  (void)pEvent;
  [self forwardTouches:pTouches phase:render::TouchPhase::Ended];
}

- (void)touchesCancelled:(NSSet<UITouch *> *)pTouches withEvent:(UIEvent *)pEvent
{
  (void)pEvent;
  [self forwardTouches:pTouches phase:render::TouchPhase::Cancelled];
}

@end

@interface EngineV4IOSViewController : UIViewController
@end

@implementation EngineV4IOSViewController

- (void)loadView
{
  self.view = [[EngineV4IOSMetalView alloc] initWithFrame:CGRectZero];
}

- (BOOL)prefersStatusBarHidden
{
  return YES;
}

- (BOOL)prefersHomeIndicatorAutoHidden
{
  return YES;
}

- (UIInterfaceOrientationMask)supportedInterfaceOrientations
{
  return UIInterfaceOrientationMaskAllButUpsideDown;
}

@end

@interface EngineV4IOSSceneDelegate : UIResponder <UIWindowSceneDelegate>
@property(nonatomic, strong) UIWindow *window;
@property(nonatomic, strong) CADisplayLink *displayLink;
@end

@implementation EngineV4IOSSceneDelegate

- (void)stopDisplayLink
{
  if (self.displayLink)
  {
    [self.displayLink invalidate];
    self.displayLink = nil;
  }
}

- (void)scene:(UIScene *)pScene willConnectToSession:(UISceneSession *)pSession options:(UISceneConnectionOptions *)pOptions
{
  (void)pSession;
  (void)pOptions;
  if (![pScene isKindOfClass:[UIWindowScene class]])
    return;

  UIWindowScene *pWindowScene = (UIWindowScene *)pScene;
  self.window = [[UIWindow alloc] initWithWindowScene:pWindowScene];
  EngineV4IOSViewController *pController = [[EngineV4IOSViewController alloc] init];
  self.window.rootViewController = pController;
  [self.window makeKeyAndVisible];
  [self.window layoutIfNeeded];

  UIView *pMetalView = pController.view;
  if ([pMetalView isKindOfClass:[EngineV4IOSMetalView class]])
    [(EngineV4IOSMetalView *)pMetalView updateDrawableSize];

  NSString *pResourcePath = [[NSBundle mainBundle] resourcePath];
  if (pResourcePath)
    chdir([pResourcePath UTF8String]);

  render::SetIOSMetalView((__bridge void *)pMetalView);

  s_bInitialized = false;
  s_bShutdownDone = false;
  if (s_pfncInit && s_pfncInit())
  {
    s_bInitialized = true;
    self.displayLink = [CADisplayLink displayLinkWithTarget:self selector:@selector(onFrame:)];
    self.displayLink.preferredFrameRateRange = CAFrameRateRangeMake(60.0f, 60.0f, 60.0f);
    [self.displayLink addToRunLoop:[NSRunLoop mainRunLoop] forMode:NSRunLoopCommonModes];
    return;
  }

  render::SetIOSMetalView(nullptr);
}

- (void)onFrame:(CADisplayLink *)pDisplayLink
{
  (void)pDisplayLink;
  if (!s_bInitialized || s_bShutdownDone)
    return;
  if (s_pfncStep && !s_pfncStep())
  {
    [self stopDisplayLink];
    ShutdownIOSGameIfNeeded();
  }
}

- (void)sceneWillResignActive:(UIScene *)pScene
{
  (void)pScene;
  render::PushIOSTouchEvent(-1, {}, render::TouchPhase::Cancelled);
  self.displayLink.paused = YES;
}

- (void)sceneDidEnterBackground:(UIScene *)pScene
{
  (void)pScene;
  render::PushIOSTouchEvent(-1, {}, render::TouchPhase::Cancelled);
  self.displayLink.paused = YES;
}

- (void)sceneDidBecomeActive:(UIScene *)pScene
{
  (void)pScene;
  if (s_bInitialized && !s_bShutdownDone)
    self.displayLink.paused = NO;
}

- (void)sceneDidDisconnect:(UIScene *)pScene
{
  (void)pScene;
  [self stopDisplayLink];
  ShutdownIOSGameIfNeeded();
}

@end

@interface EngineV4IOSAppDelegate : UIResponder <UIApplicationDelegate>
@end

@implementation EngineV4IOSAppDelegate

- (UISceneConfiguration *)application:(UIApplication *)pApplication
    configurationForConnectingSceneSession:(UISceneSession *)pConnectingSceneSession
                                   options:(UISceneConnectionOptions *)pOptions
{
  (void)pApplication;
  (void)pOptions;
  UISceneConfiguration *pConfig = [[UISceneConfiguration alloc] initWithName:@"Default Configuration"
                                                                sessionRole:pConnectingSceneSession.role];
  pConfig.delegateClass = [EngineV4IOSSceneDelegate class];
  return pConfig;
}

- (void)applicationWillTerminate:(UIApplication *)pApplication
{
  (void)pApplication;
  ShutdownIOSGameIfNeeded();
}

@end

namespace enginev4
{
  namespace ios
  {
    int RunIOSApplication(int iArgc, char **ppArgv, InitCallback pfncInit, StepCallback pfncStep,
                          ShutdownCallback pfncShutdown)
    {
      s_pfncInit = pfncInit;
      s_pfncStep = pfncStep;
      s_pfncShutdown = pfncShutdown;
      @autoreleasepool
      {
        return UIApplicationMain(iArgc, ppArgv, nil, NSStringFromClass([EngineV4IOSAppDelegate class]));
      }
    }
  } // namespace ios
} // namespace enginev4

#endif // __APPLE__ && TARGET_OS_IPHONE
