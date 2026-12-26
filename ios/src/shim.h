/* The parts of Apple's public interfaces that main.m uses, written out by hand, so that it compiles where
 * Apple's SDK is not installed. With the SDK the real headers are used instead. tests/check_names.py compares
 * the names here with the list that the .NET bindings (MIT) keep. SPDX-License-Identifier: MIT */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#pragma clang assume_nonnull begin

typedef bool BOOL;
#define YES ((BOOL)1)
#define NO ((BOOL)0)
typedef long NSInteger;
typedef unsigned long NSUInteger;
typedef double NSTimeInterval;
typedef double CGFloat;
#define nil ((id _Nullable)0)
typedef struct _NSRange { NSUInteger location, length; } NSRange;
typedef struct CGPoint { CGFloat x, y; } CGPoint;
typedef struct CGSize { CGFloat width, height; } CGSize;
typedef struct CGRect { CGPoint origin; CGSize size; } CGRect;
typedef struct UIEdgeInsets { CGFloat top, left, bottom, right; } UIEdgeInsets;
typedef struct objc_selector *SEL;
typedef struct _NSZone NSZone;
typedef struct { unsigned long state; id __unsafe_unretained _Nullable *_Nullable itemsPtr; unsigned long *_Nullable mutationsPtr; unsigned long extra[5]; } NSFastEnumerationState;
typedef const void *CFTypeRef;
typedef const struct __CFDictionary *CFDictionaryRef;
typedef const struct __CFString *CFStringRef;
typedef int32_t OSStatus;
typedef struct CGColor *CGColorRef;
typedef struct CGPath *CGPathRef;
static inline CGRect CGRectMake(CGFloat x, CGFloat y, CGFloat w, CGFloat h) { CGRect r = { { x, y }, { w, h } }; return r; }

@class NSString, NSArray, NSDictionary, NSError, NSURL, NSData, NSNotification, NSSet, NSOperationQueue, UIView, UIColor, UIWindow, UIApplication, WKWebView, NSValue, NSNumber, UIImage, NSBundle;

@protocol NSObject
- (BOOL)isKindOfClass:(Class)c;
- (BOOL)respondsToSelector:(SEL)s;
@end
@protocol NSCopying
- (id)copyWithZone:(nullable NSZone *)z;
@end
@protocol NSFastEnumeration
- (NSUInteger)countByEnumeratingWithState:(NSFastEnumerationState *)s objects:(id __unsafe_unretained _Nullable [_Nonnull])b count:(NSUInteger)n;
@end
__attribute__((objc_root_class)) @interface NSObject <NSObject>
+ (instancetype)new;
+ (instancetype)alloc;
+ (Class)class;
- (instancetype)init;
- (BOOL)isKindOfClass:(Class)c;
- (BOOL)respondsToSelector:(SEL)s;
- (void)performSelectorOnMainThread:(SEL)s withObject:(nullable id)o waitUntilDone:(BOOL)w;
- (void)performSelectorInBackground:(SEL)s withObject:(nullable id)o;
@end

/* ---- Foundation ---- */
@interface NSString : NSObject <NSCopying>
@property (readonly) NSUInteger length;
@property (readonly, nullable) const char *UTF8String;
@property (readonly) NSInteger integerValue;
+ (instancetype)stringWithFormat:(NSString *)f, ... __attribute__((format(NSString, 1, 2)));
+ (nullable instancetype)stringWithUTF8String:(const char *)s;
+ (nullable instancetype)stringWithContentsOfFile:(NSString *)p encoding:(NSUInteger)e error:(NSError *_Nullable *_Nullable)err;
- (nullable instancetype)initWithData:(NSData *)d encoding:(NSUInteger)e;
- (nullable NSData *)dataUsingEncoding:(NSUInteger)e;
- (BOOL)isEqualToString:(NSString *)s;
- (NSString *)substringWithRange:(NSRange)r;
@property (readonly, copy) NSString *lastPathComponent;
- (BOOL)hasSuffix:(NSString *)s;
- (BOOL)hasPrefix:(NSString *)s;
- (NSString *)stringByAppendingPathComponent:(NSString *)s;
@end
@interface NSConstantString : NSString @end
@interface NSArray : NSObject <NSCopying, NSFastEnumeration>
@property (readonly) NSUInteger count;
@property (readonly, nullable) id firstObject;
+ (instancetype)arrayWithObjects:(const id _Nonnull [_Nullable])o count:(NSUInteger)n;
- (id)objectAtIndexedSubscript:(NSUInteger)i;
@end
@interface NSDictionary : NSObject <NSCopying, NSFastEnumeration>
+ (instancetype)dictionaryWithObjects:(const id _Nonnull [_Nullable])o forKeys:(const id<NSCopying> _Nonnull [_Nullable])k count:(NSUInteger)n;
- (nullable id)objectForKeyedSubscript:(id)k;
@end
@interface NSMutableDictionary : NSDictionary
- (void)setObject:(nullable id)o forKeyedSubscript:(id<NSCopying>)k;
@end
@interface NSValue : NSObject
@property (readonly) CGRect CGRectValue;
@end
@interface NSNumber : NSValue <NSCopying>
@property (readonly) BOOL boolValue;
@property (readonly) NSInteger integerValue;
@property (readonly) double doubleValue;
+ (NSNumber *)numberWithInt:(int)v;
+ (NSNumber *)numberWithBool:(BOOL)v;
+ (NSNumber *)numberWithInteger:(NSInteger)v;
+ (NSNumber *)numberWithLong:(long)v;
@end
@interface NSData : NSObject <NSCopying>
@property (readonly) NSUInteger length;
- (NSString *)base64EncodedStringWithOptions:(NSUInteger)o;
- (BOOL)writeToURL:(NSURL *)u atomically:(BOOL)a;
@end
@interface NSError : NSObject
@property (readonly) NSInteger code;
@end
@interface NSURL : NSObject <NSCopying>
@property (readonly, copy, nullable) NSString *scheme, *host, *user;
@property (readonly, copy, nullable) NSNumber *port;
+ (nullable instancetype)URLWithString:(NSString *)s;
+ (instancetype)fileURLWithPath:(NSString *)p;
@end
NSString *NSTemporaryDirectory(void);
@interface NSJSONSerialization : NSObject
+ (nullable NSData *)dataWithJSONObject:(id)o options:(NSUInteger)f error:(NSError *_Nullable *_Nullable)e;
+ (nullable id)JSONObjectWithData:(NSData *)d options:(NSUInteger)f error:(NSError *_Nullable *_Nullable)e;
@end
@interface NSBundle : NSObject
+ (NSBundle *)mainBundle;
@property (readonly, copy, nullable) NSDictionary *infoDictionary;
- (nullable NSString *)pathForResource:(nullable NSString *)n ofType:(nullable NSString *)t;
@end
@interface NSUserDefaults : NSObject
+ (NSUserDefaults *)standardUserDefaults;
- (nullable NSString *)stringForKey:(NSString *)k;
- (void)setObject:(nullable id)o forKey:(NSString *)k;
- (void)removeObjectForKey:(NSString *)k;
@end
@interface NSNotification : NSObject
@property (readonly, copy, nullable) NSDictionary *userInfo;
@end
@interface NSNotificationCenter : NSObject
+ (NSNotificationCenter *)defaultCenter;
- (void)addObserver:(id)o selector:(SEL)s name:(nullable NSString *)n object:(nullable id)x;
@end
@interface NSOperationQueue : NSObject
+ (NSOperationQueue *)mainQueue;
- (void)addOperationWithBlock:(void (^)(void))b;
@end
@interface NSURLRequest : NSObject
@property (readonly, copy, nullable) NSURL *URL;
@end
@interface NSMutableURLRequest : NSURLRequest
+ (instancetype)requestWithURL:(NSURL *)u;
@property (copy) NSString *HTTPMethod;
@property (copy, nullable) NSData *HTTPBody;
@property NSTimeInterval timeoutInterval;
@property NSUInteger cachePolicy;
@property BOOL allowsCellularAccess;
- (void)setValue:(nullable NSString *)v forHTTPHeaderField:(NSString *)f;
@end
@interface NSURLResponse : NSObject @end
@interface NSHTTPURLResponse : NSURLResponse
@property (readonly) NSInteger statusCode;
@end
@interface NSURLAuthenticationChallenge : NSObject @end
@interface NSURLCredential : NSObject @end
@interface NSURLSessionConfiguration : NSObject
+ (NSURLSessionConfiguration *)ephemeralSessionConfiguration;
@property BOOL allowsCellularAccess, waitsForConnectivity, HTTPShouldSetCookies;
@property (copy, nullable) NSDictionary *connectionProxyDictionary;
@property (strong, nullable) id URLCache, URLCredentialStorage;
@property NSUInteger requestCachePolicy;
@end
@interface NSURLSessionTask : NSObject
@property (readonly) int64_t countOfBytesSent;
- (void)resume;
@end
@interface NSURLSessionDataTask : NSURLSessionTask @end
@interface NSURLSession : NSObject
+ (NSURLSession *)sessionWithConfiguration:(NSURLSessionConfiguration *)c delegate:(nullable id)d delegateQueue:(nullable NSOperationQueue *)q;
- (NSURLSessionDataTask *)dataTaskWithRequest:(NSURLRequest *)r completionHandler:(void (^)(NSData *_Nullable d, NSURLResponse *_Nullable r, NSError *_Nullable e))h;
@end
@protocol NSURLSessionTaskDelegate <NSObject>
@optional
- (void)URLSession:(NSURLSession *)s task:(NSURLSessionTask *)t willPerformHTTPRedirection:(NSHTTPURLResponse *)r newRequest:(NSURLRequest *)q completionHandler:(void (^)(NSURLRequest *_Nullable))h;
- (void)URLSession:(NSURLSession *)s task:(NSURLSessionTask *)t didReceiveChallenge:(NSURLAuthenticationChallenge *)c completionHandler:(void (^)(NSInteger, NSURLCredential *_Nullable))h;
@end

/* ---- UIKit ---- */
@interface UIColor : NSObject
+ (UIColor *)colorWithRed:(CGFloat)r green:(CGFloat)g blue:(CGFloat)b alpha:(CGFloat)a;
@property (readonly) CGColorRef CGColor;
@end
@interface UIFont : NSObject
+ (UIFont *)boldSystemFontOfSize:(CGFloat)s;
@end
@interface UIResponder : NSObject @end
@interface CALayer : NSObject
@property CGRect frame;
@property CGFloat cornerRadius;
- (void)addSublayer:(CALayer *)l;
- (void)insertSublayer:(CALayer *)l atIndex:(unsigned)i;
@end
@interface CAShapeLayer : CALayer
+ (instancetype)layer;
@property (nullable) CGPathRef path;
@property (nullable) CGColorRef fillColor, strokeColor;
@property CGFloat lineWidth;
@property (copy) NSString *fillRule, *lineCap;
@end
@interface UIBezierPath : NSObject
+ (instancetype)bezierPath;
+ (instancetype)bezierPathWithRect:(CGRect)r;
+ (instancetype)bezierPathWithRoundedRect:(CGRect)r cornerRadius:(CGFloat)c;
@property (readonly) CGPathRef CGPath;
- (void)appendPath:(UIBezierPath *)p;
- (void)moveToPoint:(CGPoint)p;
- (void)addLineToPoint:(CGPoint)p;
- (void)addArcWithCenter:(CGPoint)c radius:(CGFloat)r startAngle:(CGFloat)a endAngle:(CGFloat)b clockwise:(BOOL)w;
@end
@interface UIGestureRecognizer : NSObject
- (instancetype)initWithTarget:(nullable id)t action:(nullable SEL)a;
@property (readonly) NSInteger state;
@end
@interface UIScreenEdgePanGestureRecognizer : UIGestureRecognizer
@property NSUInteger edges;
@end
@interface UIView : UIResponder
- (instancetype)initWithFrame:(CGRect)f;
@property CGRect frame, bounds;
@property (readonly) UIEdgeInsets safeAreaInsets;
@property (copy, nullable) UIColor *backgroundColor;
@property (readonly, strong) CALayer *layer;
@property (getter=isOpaque) BOOL opaque;
@property (getter=isHidden) BOOL hidden;
- (void)addSubview:(UIView *)v;
- (void)addGestureRecognizer:(UIGestureRecognizer *)g;
- (void)setNeedsLayout;
- (void)layoutIfNeeded;
- (CGRect)convertRect:(CGRect)r fromView:(nullable UIView *)v;
+ (void)animateWithDuration:(NSTimeInterval)d animations:(void (^)(void))a;
@end
@interface UILabel : UIView
@property (copy, nullable) NSString *text;
@property (strong) UIFont *font;
@property (strong) UIColor *textColor;
@property NSInteger textAlignment, numberOfLines;
@end
@interface UIControl : UIView
- (void)addTarget:(nullable id)t action:(SEL)a forControlEvents:(NSUInteger)e;
@end
@interface UIButton : UIControl
+ (instancetype)buttonWithType:(NSInteger)t;
@property (readonly, strong, nullable) UILabel *titleLabel;
- (void)setTitle:(nullable NSString *)t forState:(NSUInteger)s;
- (void)setTitleColor:(nullable UIColor *)c forState:(NSUInteger)s;
@end
@interface UIScrollView : UIView
@property (getter=isScrollEnabled) BOOL scrollEnabled;
@property BOOL bounces;
@property NSInteger contentInsetAdjustmentBehavior;
@property CGPoint contentOffset;
@property (weak, nullable) id delegate;
@end
@protocol UIScrollViewDelegate <NSObject>
@optional
- (void)scrollViewDidScroll:(UIScrollView *)s;
@end
@class UIPopoverPresentationController;
@interface UIViewController : UIResponder
@property (readonly, nullable) UIPopoverPresentationController *popoverPresentationController;
@property (strong) UIView *view;
@property (readonly) NSInteger preferredStatusBarStyle;
@property NSInteger modalPresentationStyle, overrideUserInterfaceStyle;
@property (readonly, nullable) UIViewController *presentedViewController;
- (void)viewDidLoad;
- (void)viewDidLayoutSubviews;
- (void)viewWillDisappear:(BOOL)a;
- (void)setNeedsStatusBarAppearanceUpdate;
- (void)presentViewController:(UIViewController *)v animated:(BOOL)a completion:(void (^_Nullable)(void))c;
- (void)dismissViewControllerAnimated:(BOOL)a completion:(void (^_Nullable)(void))c;
@end
@interface UIPopoverPresentationController : NSObject
@property (nullable, strong) UIView *sourceView;
@property CGRect sourceRect;
@end
@interface UIActivityViewController : UIViewController
- (instancetype)initWithActivityItems:(NSArray *)items applicationActivities:(nullable NSArray *)a;
@end
@interface UINavigationController : UIViewController @end
@protocol UINavigationControllerDelegate <NSObject> @end
@interface UIImagePickerController : UINavigationController
+ (BOOL)isSourceTypeAvailable:(NSInteger)t;
@property NSInteger sourceType;
@property (weak, nullable) id delegate;
@end
@protocol UIImagePickerControllerDelegate <NSObject>
@optional
- (void)imagePickerController:(UIImagePickerController *)p didFinishPickingMediaWithInfo:(NSDictionary *)i;
- (void)imagePickerControllerDidCancel:(UIImagePickerController *)p;
@end
@interface UIScreen : NSObject
+ (UIScreen *)mainScreen;
@property (readonly) CGRect bounds;
@end
@interface UIWindow : UIView
@property (strong, nullable) UIViewController *rootViewController;
- (void)makeKeyAndVisible;
@end
@interface UIImage : NSObject @end
@interface UIApplication : UIResponder
+ (UIApplication *)sharedApplication;
@property (getter=isIdleTimerDisabled) BOOL idleTimerDisabled;
- (void)openURL:(NSURL *)u options:(NSDictionary *)o completionHandler:(void (^_Nullable)(BOOL))h;
@end
@protocol UIApplicationDelegate <NSObject>
@optional
- (BOOL)application:(UIApplication *)a didFinishLaunchingWithOptions:(nullable NSDictionary *)o;
@property (strong, nullable) UIWindow *window;
@end
int UIApplicationMain(int argc, char *_Nullable argv[_Nullable], NSString *_Nullable principal, NSString *_Nullable delegate);
extern NSString *const UIKeyboardWillChangeFrameNotification, *const UIKeyboardFrameEndUserInfoKey, *const UIKeyboardAnimationDurationUserInfoKey;
extern NSString *const UIApplicationDidEnterBackgroundNotification, *const UIApplicationWillEnterForegroundNotification, *const UIImagePickerControllerOriginalImage;
extern NSString *const kCAFillRuleEvenOdd, *const kCALineCapRound;

/* ---- WebKit ---- */
@class WKUserContentController;
@interface WKScriptMessage : NSObject
@property (readonly, copy) id body;
@property (readonly, copy) NSString *name;
@end
@protocol WKScriptMessageHandler <NSObject>
- (void)userContentController:(WKUserContentController *)c didReceiveScriptMessage:(WKScriptMessage *)m;
@end
@interface WKUserScript : NSObject
- (instancetype)initWithSource:(NSString *)s injectionTime:(NSInteger)t forMainFrameOnly:(BOOL)m;
@end
@interface WKUserContentController : NSObject
- (void)addUserScript:(WKUserScript *)s;
- (void)addScriptMessageHandler:(id<WKScriptMessageHandler>)h name:(NSString *)n;
@end
@interface WKWebsiteDataStore : NSObject
+ (WKWebsiteDataStore *)nonPersistentDataStore;
@end
@interface WKWebViewConfiguration : NSObject
@property (strong) WKUserContentController *userContentController;
@property (strong) WKWebsiteDataStore *websiteDataStore;
@end
@interface WKNavigationAction : NSObject
@property (readonly, copy) NSURLRequest *request;
@end
@protocol WKNavigationDelegate <NSObject>
@optional
- (void)webView:(WKWebView *)w decidePolicyForNavigationAction:(WKNavigationAction *)a decisionHandler:(void (^)(NSInteger))h;
- (void)webViewWebContentProcessDidTerminate:(WKWebView *)w;
@end
@interface WKWebView : UIView
- (instancetype)initWithFrame:(CGRect)f configuration:(WKWebViewConfiguration *)c;
@property (weak, nullable) id<WKNavigationDelegate> navigationDelegate;
@property (readonly, strong) UIScrollView *scrollView;
@property BOOL allowsLinkPreview;
- (nullable id)loadHTMLString:(NSString *)s baseURL:(nullable NSURL *)u;
- (void)evaluateJavaScript:(NSString *)s completionHandler:(void (^_Nullable)(id _Nullable, NSError *_Nullable))h;
@end

/* ---- AVFoundation, CoreImage, Security ---- */
@interface AVCaptureDevice : NSObject
+ (nullable AVCaptureDevice *)defaultDeviceWithMediaType:(NSString *)t;
+ (NSInteger)authorizationStatusForMediaType:(NSString *)t;
+ (void)requestAccessForMediaType:(NSString *)t completionHandler:(void (^)(BOOL))h;
@property (readonly) BOOL hasTorch;
@property NSInteger torchMode;
- (BOOL)lockForConfiguration:(NSError *_Nullable *_Nullable)e;
- (void)unlockForConfiguration;
@end
@interface AVCaptureInput : NSObject @end
@interface AVCaptureDeviceInput : AVCaptureInput
+ (nullable instancetype)deviceInputWithDevice:(AVCaptureDevice *)d error:(NSError *_Nullable *_Nullable)e;
@end
@interface AVCaptureOutput : NSObject @end
@interface AVMetadataObject : NSObject @end
@interface AVMetadataMachineReadableCodeObject : AVMetadataObject
@property (readonly, copy, nullable) NSString *stringValue;
@end
@class AVCaptureConnection;
@protocol AVCaptureMetadataOutputObjectsDelegate <NSObject>
@optional
- (void)captureOutput:(AVCaptureOutput *)o didOutputMetadataObjects:(NSArray *)a fromConnection:(AVCaptureConnection *)c;
@end
@interface AVCaptureMetadataOutput : AVCaptureOutput
- (void)setMetadataObjectsDelegate:(nullable id<AVCaptureMetadataOutputObjectsDelegate>)d queue:(nullable id)q;
@property (readonly) NSArray *availableMetadataObjectTypes;
@property (copy, nullable) NSArray *metadataObjectTypes;
@end
@interface AVCaptureSession : NSObject
- (BOOL)canAddInput:(AVCaptureInput *)i;
- (void)addInput:(AVCaptureInput *)i;
- (BOOL)canAddOutput:(AVCaptureOutput *)o;
- (void)addOutput:(AVCaptureOutput *)o;
- (void)startRunning;
- (void)stopRunning;
@end
@interface AVCaptureVideoPreviewLayer : CALayer
+ (instancetype)layerWithSession:(AVCaptureSession *)s;
@property (copy) NSString *videoGravity;
@end
extern NSString *const AVMediaTypeVideo, *const AVMetadataObjectTypeQRCode, *const AVLayerVideoGravityResizeAspectFill;
@interface CIImage : NSObject
- (nullable instancetype)initWithImage:(UIImage *)i;
- (CIImage *)imageByApplyingFilter:(NSString *)n withInputParameters:(nullable NSDictionary *)p;
@end
@interface CIFeature : NSObject @end
@interface CIQRCodeFeature : CIFeature
@property (readonly, nullable) NSString *messageString;
@end
@interface CIDetector : NSObject
+ (nullable CIDetector *)detectorOfType:(NSString *)t context:(nullable id)c options:(nullable NSDictionary *)o;
- (NSArray *)featuresInImage:(CIImage *)i;
@end
extern NSString *const CIDetectorTypeQRCode, *const CIDetectorAccuracy, *const CIDetectorAccuracyHigh;
extern const CFStringRef kSecClass, kSecClassGenericPassword, kSecAttrService, kSecAttrAccount, kSecValueData, kSecReturnData, kSecAttrAccessible, kSecAttrAccessibleWhenUnlockedThisDeviceOnly;
extern const CFTypeRef kCFBooleanTrue;
OSStatus SecItemAdd(CFDictionaryRef q, CFTypeRef _Nullable *_Nullable r);
OSStatus SecItemDelete(CFDictionaryRef q);
OSStatus SecItemCopyMatching(CFDictionaryRef q, CFTypeRef _Nullable *_Nullable r);

/* ---- the system library ---- */
struct in_addr { uint32_t s_addr; };
struct sockaddr { uint8_t sa_len, sa_family; char sa_data[14]; };
struct sockaddr_in { uint8_t sin_len, sin_family; uint16_t sin_port; struct in_addr sin_addr; char sin_zero[8]; };
struct ifaddrs { struct ifaddrs *_Nullable ifa_next; char *ifa_name; unsigned ifa_flags; struct sockaddr *_Nullable ifa_addr, *_Nullable ifa_netmask, *_Nullable ifa_dstaddr; void *_Nullable ifa_data; };
int getifaddrs(struct ifaddrs *_Nullable *_Nonnull);
void freeifaddrs(struct ifaddrs *_Nullable);
int strcmp(const char *, const char *);
unsigned long strtoul(const char *, char *_Nullable *_Nullable, int);
#define AF_INET 2
#define ntohl(x) __builtin_bswap32(x)
extern struct dispatch_queue_s _dispatch_main_q;
#define dispatch_get_main_queue() ((__bridge id)(void *)&_dispatch_main_q)

/* values, as documented */
enum { NSUTF8StringEncoding = 4, NSURLErrorTimedOut = -1001, NSURLRequestReloadIgnoringLocalCacheData = 1, NSURLSessionAuthChallengeRejectProtectionSpace = 3 };
enum { UIStatusBarStyleLightContent = 1, UIStatusBarStyleDarkContent = 3, UIUserInterfaceStyleLight = 1, UIUserInterfaceStyleDark = 2, UIModalPresentationFullScreen = 0, UIRectEdgeLeft = 2,
       UIGestureRecognizerStateEnded = 3, UIScrollViewContentInsetAdjustmentNever = 2, UIImagePickerControllerSourceTypePhotoLibrary = 0, UIButtonTypeCustom = 0, UIButtonTypeSystem = 1,
       UIControlStateNormal = 0, UIControlEventTouchUpInside = 1 << 6, NSTextAlignmentCenter = 1 };
enum { WKUserScriptInjectionTimeAtDocumentStart = 0, WKNavigationActionPolicyCancel = 0, WKNavigationActionPolicyAllow = 1 };
enum { AVAuthorizationStatusNotDetermined = 0, AVAuthorizationStatusAuthorized = 3, AVCaptureTorchModeOff = 0, AVCaptureTorchModeOn = 1 };
#pragma clang assume_nonnull end
