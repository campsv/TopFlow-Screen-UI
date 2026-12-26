/* TopFlow manager for iPhone: the window around the same pages as on Android (app/www).
 * The pages can only talk to this file; nothing is loaded from the network. SPDX-License-Identifier: MIT */
#if __has_include(<UIKit/UIKit.h>)
#import <AVFoundation/AVFoundation.h>
#import <CoreImage/CoreImage.h>
#import <Security/Security.h>
#import <UIKit/UIKit.h>
#import <WebKit/WebKit.h>
#include <ifaddrs.h>
#include <netinet/in.h>
#include <stdlib.h>
#include <string.h>
#else
#include "shim.h"
#endif
#include "addr.h"
#include "qr.h"

static UIColor *colour(NSString *s)           /* "#rrggbb" */
{
    const char *u = [s isKindOfClass:[NSString class]] && s.length == 7 ? s.UTF8String : "#151a38";
    unsigned long v = strtoul(u + 1, NULL, 16);
    return [UIColor colorWithRed:(v >> 16 & 255) / 255.0 green:(v >> 8 & 255) / 255.0 blue:(v & 255) / 255.0 alpha:1];
}
static NSString *str(id v) { return [v isKindOfClass:[NSString class]] ? v : @""; }
static BOOL yes(id v) { return [v isKindOfClass:[NSNumber class]] && [v boolValue]; }
static NSString *json(id o)
{
    NSData *d = [NSJSONSerialization dataWithJSONObject:o options:0 error:NULL];
    return d ? [[NSString alloc] initWithData:d encoding:NSUTF8StringEncoding] : @"{}";
}
static NSString *quoted(NSString *s)          /* a JavaScript string */
{
    NSString *a = json(@[ s ]);
    return [a substringWithRange:(NSRange){ 1, a.length - 2 }];
}

/* ------------------------------------------------ small settings; secrets go to the keychain */

static NSMutableDictionary *kept;             /* for phones where the keychain can't be used: until the app is closed */

static void keep(NSString *k, NSString *v, BOOL secret)
{
    if (!secret) {
        if (v.length) [[NSUserDefaults standardUserDefaults] setObject:v forKey:k];
        else [[NSUserDefaults standardUserDefaults] removeObjectForKey:k];
        return;
    }
    if (!kept) kept = [NSMutableDictionary new];
    kept[k] = v;
    NSDictionary *q = @{ (__bridge id)kSecClass: (__bridge id)kSecClassGenericPassword, (__bridge id)kSecAttrService: @"topflow", (__bridge id)kSecAttrAccount: k };
    SecItemDelete((__bridge CFDictionaryRef)q);
    if (!v.length) return;
    NSDictionary *a = @{ (__bridge id)kSecClass: (__bridge id)kSecClassGenericPassword, (__bridge id)kSecAttrService: @"topflow", (__bridge id)kSecAttrAccount: k,
                         (__bridge id)kSecAttrAccessible: (__bridge id)kSecAttrAccessibleWhenUnlockedThisDeviceOnly, (__bridge id)kSecValueData: [v dataUsingEncoding:NSUTF8StringEncoding] };
    SecItemAdd((__bridge CFDictionaryRef)a, NULL);
}

static NSString *kept_(NSString *k, BOOL secret)
{
    if (!secret) return str([[NSUserDefaults standardUserDefaults] stringForKey:k]);
    if (kept[k]) return kept[k];
    NSDictionary *q = @{ (__bridge id)kSecClass: (__bridge id)kSecClassGenericPassword, (__bridge id)kSecAttrService: @"topflow", (__bridge id)kSecAttrAccount: k, (__bridge id)kSecReturnData: (__bridge id)kCFBooleanTrue };
    CFTypeRef r = NULL;
    if (SecItemCopyMatching((__bridge CFDictionaryRef)q, &r) != 0 || !r) return @"";
    NSData *d = (__bridge_transfer NSData *)r;
    return [[NSString alloc] initWithData:d encoding:NSUTF8StringEncoding] ?: @"";
}

/* ------------------------------------------------ the Wi-Fi this phone is on */

static NSDictionary *where(void)
{
    struct ifaddrs *all = NULL;
    NSString *ip = @"", *gw = @"";
    if (!getifaddrs(&all))
        for (struct ifaddrs *i = all; i; i = i->ifa_next) {
            if (strcmp(i->ifa_name, "en0") || !i->ifa_addr || !i->ifa_netmask || i->ifa_addr->sa_family != AF_INET) continue;
            uint32_t a = ntohl(((struct sockaddr_in *)(void *)i->ifa_addr)->sin_addr.s_addr), m = ntohl(((struct sockaddr_in *)(void *)i->ifa_netmask)->sin_addr.s_addr), g = (a & m) | 1;
            ip = [NSString stringWithFormat:@"%u.%u.%u.%u", a >> 24, a >> 16 & 255, a >> 8 & 255, a & 255];
            gw = [NSString stringWithFormat:@"%u.%u.%u.%u", g >> 24, g >> 16 & 255, g >> 8 & 255, g & 255];      /* the router is nearly always the first address */
        }
    freeifaddrs(all);
    return @{ @"ip": ip, @"gateway": gw };
}

/* ------------------------------------------------ QR codes from the camera */

@interface TFScan : UIViewController <AVCaptureMetadataOutputObjectsDelegate>
@property (copy, nonatomic) void (^done)(NSString *text, BOOL album);
@end
@implementation TFScan {
    AVCaptureSession *session;
    AVCaptureVideoPreviewLayer *preview;
    AVCaptureDevice *camera;
    CAShapeLayer *dark, *corners;
    UILabel *hint;
    NSArray *buttons;
    BOOL over, lit;
}
- (UIButton *)button:(NSString *)t action:(SEL)a
{
    UIButton *b = [UIButton buttonWithType:UIButtonTypeSystem];
    [b setTitle:t forState:UIControlStateNormal];
    [b setTitleColor:colour(@"#ffffff") forState:UIControlStateNormal];
    b.titleLabel.font = [UIFont boldSystemFontOfSize:16];
    b.backgroundColor = colour(@"#344077");
    b.layer.cornerRadius = 18;
    [b addTarget:self action:a forControlEvents:UIControlEventTouchUpInside];
    [self.view addSubview:b];
    return b;
}
- (void)viewDidLoad
{
    [super viewDidLoad];
    self.view.backgroundColor = colour(@"#000000");
    dark = [CAShapeLayer layer];
    dark.fillRule = kCAFillRuleEvenOdd;
    dark.fillColor = [UIColor colorWithRed:0 green:0 blue:0 alpha:.6].CGColor;
    corners = [CAShapeLayer layer];
    corners.fillColor = [UIColor colorWithRed:0 green:0 blue:0 alpha:0].CGColor;
    corners.strokeColor = colour(@"#63e8b4").CGColor;
    corners.lineWidth = 4;
    corners.lineCap = kCALineCapRound;
    [self.view.layer addSublayer:dark];
    [self.view.layer addSublayer:corners];
    hint = [[UILabel alloc] initWithFrame:CGRectMake(0, 0, 10, 10)];
    hint.text = @"将二维码置于框内";
    hint.font = [UIFont boldSystemFontOfSize:18];
    hint.textColor = colour(@"#ffffff");
    hint.textAlignment = NSTextAlignmentCenter;
    hint.numberOfLines = 0;
    [self.view addSubview:hint];
    buttons = @[ [self button:@"取消" action:@selector(cancel)], [self button:@"从相册选择" action:@selector(album)], [self button:@"打开闪光灯" action:@selector(light)] ];
    ((UIView *)buttons[2]).hidden = YES;
    NSInteger s = [AVCaptureDevice authorizationStatusForMediaType:AVMediaTypeVideo];
    if (s == AVAuthorizationStatusAuthorized) [self start];
    else if (s == AVAuthorizationStatusNotDetermined)
        [AVCaptureDevice requestAccessForMediaType:AVMediaTypeVideo completionHandler:^(BOOL ok) {
            [self performSelectorOnMainThread:ok ? @selector(start) : @selector(refused) withObject:nil waitUntilDone:NO];
        }];
    else [self refused];
}
- (void)refused { hint.text = @"未获得相机权限，无法扫码。\n可从相册选择图片，或在系统设置中允许使用相机。"; }
- (void)start
{
    camera = [AVCaptureDevice defaultDeviceWithMediaType:AVMediaTypeVideo];
    AVCaptureDeviceInput *in = camera ? [AVCaptureDeviceInput deviceInputWithDevice:camera error:NULL] : nil;
    AVCaptureMetadataOutput *out = [AVCaptureMetadataOutput new];
    session = [AVCaptureSession new];
    if (over) return;
    if (!in || ![session canAddInput:in] || ![session canAddOutput:out]) { hint.text = @"相机无法打开，可能正被其他 App 使用。\n可从相册选择图片。"; return; }
    [session addInput:in];
    [session addOutput:out];
    [out setMetadataObjectsDelegate:self queue:dispatch_get_main_queue()];
    out.metadataObjectTypes = @[ AVMetadataObjectTypeQRCode ];
    preview = [AVCaptureVideoPreviewLayer layerWithSession:session];
    preview.videoGravity = AVLayerVideoGravityResizeAspectFill;
    [self.view.layer insertSublayer:preview atIndex:0];
    ((UIView *)buttons[2]).hidden = !camera.hasTorch;
    [self.view setNeedsLayout];
    [session performSelectorInBackground:@selector(startRunning) withObject:nil];
}
- (void)viewDidLayoutSubviews
{
    [super viewDidLayoutSubviews];
    CGSize z = self.view.bounds.size;
    UIEdgeInsets e = self.view.safeAreaInsets;
    CGFloat s = z.width * .72, x = (z.width - s) / 2, y = (z.height - s) / 2, r = 28, k = s * .14, w = (z.width - 48) / 3, q = 3.14159265358979 / 2;
    preview.frame = self.view.bounds;
    dark.frame = corners.frame = self.view.bounds;
    UIBezierPath *p = [UIBezierPath bezierPathWithRect:self.view.bounds];
    [p appendPath:[UIBezierPath bezierPathWithRoundedRect:CGRectMake(x, y, s, s) cornerRadius:r]];
    dark.path = p.CGPath;
    p = [UIBezierPath bezierPath];
    for (int i = 0; i < 4; i++) {             /* clockwise from the top left: in along one side, round the corner, out along the next */
        CGFloat ux = i == 0 || i == 3 ? 1 : -1, uy = i < 2 ? 1 : -1, cx = ux > 0 ? x : x + s, cy = uy > 0 ? y : y + s;
        CGPoint a = { cx, cy + uy * (r + k) }, b = { cx + ux * (r + k), cy }, c = { cx + ux * r, cy + uy * r };
        if (i & 1) { CGPoint t = a; a = b; b = t; }
        [p moveToPoint:a];
        [p addArcWithCenter:c radius:r startAngle:q * (2 + i) endAngle:q * (3 + i) clockwise:YES];
        [p addLineToPoint:b];
    }
    corners.path = p.CGPath;
    hint.frame = CGRectMake(24, e.top + 28, z.width - 48, 90);
    for (NSUInteger i = 0; i < buttons.count; i++) ((UIView *)buttons[i]).frame = CGRectMake(12 + i * (w + 12), z.height - e.bottom - 76, w, 52);
}
- (void)captureOutput:(AVCaptureOutput *)o didOutputMetadataObjects:(NSArray *)a fromConnection:(AVCaptureConnection *)c
{
    for (id m in a)
        if (!over && [m isKindOfClass:[AVMetadataMachineReadableCodeObject class]] && [(AVMetadataMachineReadableCodeObject *)m stringValue].length) [self end:[(AVMetadataMachineReadableCodeObject *)m stringValue] album:NO];
}
- (void)cancel { [self end:nil album:NO]; }
- (void)album { [self end:nil album:YES]; }
- (void)light
{
    if (![camera lockForConfiguration:NULL]) return;
    lit = !lit;
    camera.torchMode = lit ? AVCaptureTorchModeOn : AVCaptureTorchModeOff;
    [camera unlockForConfiguration];
    [(UIButton *)buttons[2] setTitle:lit ? @"关闭闪光灯" : @"打开闪光灯" forState:UIControlStateNormal];
}
- (void)end:(NSString *)t album:(BOOL)album
{
    if (over) return;
    over = YES;
    if (session) [session performSelectorInBackground:@selector(stopRunning) withObject:nil];
    void (^f)(NSString *, BOOL) = self.done;
    self.done = nil;
    [self dismissViewControllerAnimated:YES completion:^{ if (f) f(t, album); }];
}
- (NSInteger)preferredStatusBarStyle { return UIStatusBarStyleLightContent; }
@end

/* ------------------------------------------------ the window */

@interface TFMain : UIViewController <WKScriptMessageHandler, WKNavigationDelegate, UIScrollViewDelegate, UIImagePickerControllerDelegate, UINavigationControllerDelegate, NSURLSessionTaskDelegate>
@end
@implementation TFMain {
    WKWebView *web;
    NSURLSession *net;
    CGFloat keys;                             /* how much the keyboard covers */
    BOOL light;                               /* dark text on the status bar */
}
- (void)viewDidLoad
{
    [super viewDidLoad];
    self.view.backgroundColor = colour(nil);
    self.overrideUserInterfaceStyle = UIUserInterfaceStyleDark;
    NSURLSessionConfiguration *n = [NSURLSessionConfiguration ephemeralSessionConfiguration];
    n.allowsCellularAccess = NO;              /* the device is on the Wi-Fi, also when that has no internet */
    n.waitsForConnectivity = NO;
    n.HTTPShouldSetCookies = NO;
    n.URLCache = nil;
    n.URLCredentialStorage = nil;
    n.connectionProxyDictionary = @{};
    net = [NSURLSession sessionWithConfiguration:n delegate:self delegateQueue:[NSOperationQueue mainQueue]];

    WKWebViewConfiguration *c = [WKWebViewConfiguration new];
    c.websiteDataStore = [WKWebsiteDataStore nonPersistentDataStore];
    [c.userContentController addScriptMessageHandler:self name:@"host"];
    [c.userContentController addUserScript:[[WKUserScript alloc] initWithSource:@"window.Host={call:function(i,n,a){webkit.messageHandlers.host.postMessage([i,n,a])}}" injectionTime:WKUserScriptInjectionTimeAtDocumentStart forMainFrameOnly:YES]];
    web = [[WKWebView alloc] initWithFrame:self.view.bounds configuration:c];
    web.navigationDelegate = self;
    web.allowsLinkPreview = NO;
    web.opaque = NO;
    web.backgroundColor = web.scrollView.backgroundColor = colour(nil);
    web.scrollView.scrollEnabled = NO;        /* the page scrolls inside itself */
    web.scrollView.bounces = NO;
    web.scrollView.contentInsetAdjustmentBehavior = UIScrollViewContentInsetAdjustmentNever;
    web.scrollView.delegate = self;
    [self.view addSubview:web];
    UIScreenEdgePanGestureRecognizer *g = [[UIScreenEdgePanGestureRecognizer alloc] initWithTarget:self action:@selector(swiped:)];
    g.edges = UIRectEdgeLeft;
    [self.view addGestureRecognizer:g];
    NSNotificationCenter *o = [NSNotificationCenter defaultCenter];
    [o addObserver:self selector:@selector(keyboard:) name:UIKeyboardWillChangeFrameNotification object:nil];
    [o addObserver:self selector:@selector(away) name:UIApplicationDidEnterBackgroundNotification object:nil];
    [o addObserver:self selector:@selector(back) name:UIApplicationWillEnterForegroundNotification object:nil];
    [self page];
}
- (void)page
{
    NSString *f = [[NSBundle mainBundle] pathForResource:@"index" ofType:@"html"];
    [web loadHTMLString:(f ? [NSString stringWithContentsOfFile:f encoding:NSUTF8StringEncoding error:NULL] : nil) ?: @"" baseURL:nil];
}
- (void)viewDidLayoutSubviews
{
    [super viewDidLayoutSubviews];
    CGRect b = self.view.bounds;
    CGFloat t = self.view.safeAreaInsets.top;
    web.frame = CGRectMake(0, t, b.size.width, b.size.height - t - keys);
}
- (NSInteger)preferredStatusBarStyle { return light ? UIStatusBarStyleDarkContent : UIStatusBarStyleLightContent; }
- (void)scrollViewDidScroll:(UIScrollView *)s { if (s.contentOffset.y != 0 || s.contentOffset.x != 0) s.contentOffset = (CGPoint){ 0, 0 }; }
- (void)keyboard:(NSNotification *)n
{
    CGRect f = [self.view convertRect:[(NSValue *)n.userInfo[UIKeyboardFrameEndUserInfoKey] CGRectValue] fromView:nil];
    CGFloat c = self.view.bounds.size.height - f.origin.y;
    keys = c > 0 && f.size.height > 0 ? c : 0;
    [self.view setNeedsLayout];
    [UIView animateWithDuration:[(NSNumber *)n.userInfo[UIKeyboardAnimationDurationUserInfoKey] doubleValue] animations:^{ [self.view layoutIfNeeded]; }];
}
- (void)swiped:(UIGestureRecognizer *)g { if (g.state == UIGestureRecognizerStateEnded) [self js:@"window.hostBack&&hostBack()"]; }
- (void)away { [self js:@"window.hostShown&&hostShown(false)"]; }
- (void)back { [self js:@"window.hostShown&&hostShown(true)"]; }
- (void)js:(NSString *)s { [web evaluateJavaScript:s completionHandler:nil]; }
- (void)reply:(NSInteger)i with:(NSDictionary *)o { [self js:[NSString stringWithFormat:@"hostReply(%ld,%@)", (long)i, quoted(json(o))]]; }
- (void)text:(NSString *)t from:(NSString *)f { [self js:[NSString stringWithFormat:@"hostText(%@,%@)", quoted(t), quoted(f)]]; }

/* only our own page */
- (void)webView:(WKWebView *)w decidePolicyForNavigationAction:(WKNavigationAction *)a decisionHandler:(void (^)(NSInteger))h
{
    h([str(a.request.URL.scheme) isEqualToString:@"about"] ? WKNavigationActionPolicyAllow : WKNavigationActionPolicyCancel);
}
- (void)webViewWebContentProcessDidTerminate:(WKWebView *)w { [self page]; }

- (void)userContentController:(WKUserContentController *)c didReceiveScriptMessage:(WKScriptMessage *)m
{
    NSArray *b = m.body;
    if (![b isKindOfClass:[NSArray class]] || b.count != 3 || ![b[0] isKindOfClass:[NSNumber class]]) return;
    NSInteger i = [(NSNumber *)b[0] integerValue];
    NSString *n = str(b[1]);
    NSDictionary *q = [NSJSONSerialization JSONObjectWithData:[str(b[2]) dataUsingEncoding:NSUTF8StringEncoding] options:0 error:NULL];
    if (![q isKindOfClass:[NSDictionary class]]) q = @{};

    if ([n isEqualToString:@"http"]) { [self http:q reply:i]; return; }
    if ([n isEqualToString:@"net"]) { [self reply:i with:where()]; return; }
    if ([n isEqualToString:@"load"]) { [self reply:i with:@{ @"v": kept_(str(q[@"k"]), yes(q[@"secret"])) }]; return; }
    if ([n isEqualToString:@"save"]) { keep(str(q[@"k"]), str(q[@"v"]), yes(q[@"secret"])); [self reply:i with:@{}]; return; }
    if ([n isEqualToString:@"qr"]) { [self qr:str(q[@"text"]) reply:i]; return; }
    if ([n isEqualToString:@"start"]) {
        NSDictionary *w = where();
        [self reply:i with:@{ @"version": str([NSBundle mainBundle].infoDictionary[@"CFBundleShortVersionString"]), @"os": @"ios", @"gateway": w[@"gateway"], @"ip": kept_(@"ip", NO), @"token": kept_(@"token", YES), @"theme": kept_(@"theme", NO), @"text": @"", @"from": @"" }];
        return;
    }
    if ([n isEqualToString:@"awake"]) [UIApplication sharedApplication].idleTimerDisabled = yes(q[@"on"]);
    else if ([n isEqualToString:@"color"]) {
        self.view.backgroundColor = colour(q[@"top"]);
        web.backgroundColor = web.scrollView.backgroundColor = colour(q[@"page"]);
        self.overrideUserInterfaceStyle = yes(q[@"dark"]) ? UIUserInterfaceStyleDark : UIUserInterfaceStyleLight;
        light = !yes(q[@"topdark"]);
        [self setNeedsStatusBarAppearanceUpdate];
    }
    else if ([n isEqualToString:@"openapp"]) {       /* the speed tests: their page opens the app when it is there, or offers it */
        BOOL cn = [str(q[@"app"]) isEqualToString:@"taier"];
        [[UIApplication sharedApplication] openURL:[NSURL URLWithString:cn ? @"https://apps.apple.com/app/id1668623776" : @"https://www.speedtest.net/"] options:@{} completionHandler:nil];
    }
    else if ([n isEqualToString:@"share"] && !self.presentedViewController) {     /* an exported table, as a file to keep or send */
        NSString *name = [str(q[@"name"]) lastPathComponent];
        if (![name hasSuffix:@".csv"] && ![name hasSuffix:@".json"]) name = @"topflow.csv";
        NSURL *f = [NSURL fileURLWithPath:[NSTemporaryDirectory() stringByAppendingPathComponent:name]];
        if ([[str(q[@"text"]) dataUsingEncoding:NSUTF8StringEncoding] writeToURL:f atomically:YES]) {
            UIActivityViewController *a = [[UIActivityViewController alloc] initWithActivityItems:@[f] applicationActivities:nil];
            a.popoverPresentationController.sourceView = self.view;
            a.popoverPresentationController.sourceRect = CGRectMake(self.view.bounds.size.width / 2, self.view.bounds.size.height - 40, 1, 1);
            [self presentViewController:a animated:YES completion:nil];
        }
    }
    else if ([n isEqualToString:@"web"]) {
        NSURL *u = [NSURL URLWithString:str(q[@"url"])];
        if (u && [str(u.scheme) isEqualToString:@"http"] && addr_private(str(u.host).UTF8String)) [[UIApplication sharedApplication] openURL:u options:@{} completionHandler:nil];
        else if (u && !u.user && [str(u.scheme) isEqualToString:@"https"] && [str(u.host) isEqualToString:@"login.tailscale.com"] && [str(q[@"url"]) hasPrefix:@"https://login.tailscale.com/a/"]) [[UIApplication sharedApplication] openURL:u options:@{} completionHandler:nil];
    }
    else if ([n isEqualToString:@"scan"] && !self.presentedViewController) {
        TFScan *s = [TFScan new];
        s.modalPresentationStyle = UIModalPresentationFullScreen;
        s.done = ^(NSString *t, BOOL album) { if (album) [self album]; else if (t) [self text:t from:@"camera"]; };
        [self presentViewController:s animated:YES completion:nil];
    }
    else if ([n isEqualToString:@"album"] && !self.presentedViewController) [self album];
    [self reply:i with:@{}];
}

- (void)qr:(NSString *)t reply:(NSInteger)i
{
    static qr_code_t q;
    static char bits[QR_MAX_SIZE * QR_MAX_SIZE + 1];
    int n = 0;
    if (qr_encode(&q, t.UTF8String))
        for (int y = 0; y < q.size; y++) for (int x = 0; x < q.size; x++) bits[n++] = q.m[y][x] ? '1' : '0';
    bits[n] = 0;
    [self reply:i with:@{ @"size": @(n ? q.size : 0), @"bits": [NSString stringWithUTF8String:bits] ?: @"" }];
}

/* ---- the device: plain HTTP to one private address, port 9461 or 9470. status -1 no connection, -2 no answer in time */
- (void)http:(NSDictionary *)q reply:(NSInteger)i
{
    NSURL *u = [NSURL URLWithString:str(q[@"url"])];
    NSInteger p = u.port.integerValue;
    if (!u || ![str(u.scheme) isEqualToString:@"http"] || u.user || (p != 9461 && p != 9470) || !addr_private(str(u.host).UTF8String)) { [self reply:i with:@{ @"status": @(-1), @"sent": @NO, @"body": @"" }]; return; }
    NSMutableURLRequest *r = [NSMutableURLRequest requestWithURL:u];
    NSNumber *ms = q[@"timeout"];
    NSString *token = str(q[@"token"]), *basic = str(q[@"basic"]);
    r.timeoutInterval = [ms isKindOfClass:[NSNumber class]] ? ms.doubleValue / 1000 : 15;
    r.cachePolicy = NSURLRequestReloadIgnoringLocalCacheData;
    r.HTTPMethod = [str(q[@"method"]) isEqualToString:@"POST"] ? @"POST" : @"GET";
    if (token.length) [r setValue:[NSString stringWithFormat:@"Bearer %@", token] forHTTPHeaderField:@"Authorization"];
    if (basic.length) [r setValue:[NSString stringWithFormat:@"Basic %@", [[basic dataUsingEncoding:NSUTF8StringEncoding] base64EncodedStringWithOptions:0]] forHTTPHeaderField:@"Authorization"];
    if ([r.HTTPMethod isEqualToString:@"POST"]) {
        r.HTTPBody = [str(q[@"body"]) dataUsingEncoding:NSUTF8StringEncoding];
        [r setValue:@"application/json; charset=utf-8" forHTTPHeaderField:@"Content-Type"];
    }
    __block __weak NSURLSessionDataTask *w = nil;
    NSURLSessionDataTask *t = [net dataTaskWithRequest:r completionHandler:^(NSData *d, NSURLResponse *a, NSError *e) {
        BOOL sent = w.countOfBytesSent > 0;
        if (e || ![a isKindOfClass:[NSHTTPURLResponse class]]) { [self reply:i with:@{ @"status": @(e.code == NSURLErrorTimedOut && sent ? -2 : -1), @"sent": @(sent), @"body": @"" }]; return; }
        [self reply:i with:@{ @"status": @([(NSHTTPURLResponse *)a statusCode]), @"sent": @YES, @"body": (d ? [[NSString alloc] initWithData:d encoding:NSUTF8StringEncoding] : nil) ?: @"" }];
    }];
    w = t;
    [t resume];
}
- (void)URLSession:(NSURLSession *)s task:(NSURLSessionTask *)t willPerformHTTPRedirection:(NSHTTPURLResponse *)r newRequest:(NSURLRequest *)q completionHandler:(void (^)(NSURLRequest *))h { h(nil); }
- (void)URLSession:(NSURLSession *)s task:(NSURLSessionTask *)t didReceiveChallenge:(NSURLAuthenticationChallenge *)c completionHandler:(void (^)(NSInteger, NSURLCredential *))h { h(NSURLSessionAuthChallengeRejectProtectionSpace, nil); }

/* ---- a picture from the album: the system's own picker, which hands over just that one */
- (void)album
{
    if (![UIImagePickerController isSourceTypeAvailable:UIImagePickerControllerSourceTypePhotoLibrary]) return;
    UIImagePickerController *p = [UIImagePickerController new];
    p.sourceType = UIImagePickerControllerSourceTypePhotoLibrary;
    p.delegate = self;
    [self presentViewController:p animated:YES completion:nil];
}
- (void)imagePickerControllerDidCancel:(UIImagePickerController *)p { [self dismissViewControllerAnimated:YES completion:nil]; }
- (void)imagePickerController:(UIImagePickerController *)p didFinishPickingMediaWithInfo:(NSDictionary *)i
{
    id m = i[UIImagePickerControllerOriginalImage];
    [self dismissViewControllerAnimated:YES completion:^{ [self performSelectorInBackground:@selector(find:) withObject:m]; }];
}
- (void)find:(UIImage *)m
{
    @autoreleasepool {
        CIImage *c = m ? [[CIImage alloc] initWithImage:m] : nil;
        CIDetector *d = [CIDetector detectorOfType:CIDetectorTypeQRCode context:nil options:@{ CIDetectorAccuracy: CIDetectorAccuracyHigh }];
        NSString *t = nil;
        for (int k = 0; c && !t && k < 2; k++)                          /* some codes are light on dark */
            for (id f in [d featuresInImage:k ? [c imageByApplyingFilter:@"CIColorInvert" withInputParameters:nil] : c])
                if (!t.length && [f isKindOfClass:[CIQRCodeFeature class]]) t = [(CIQRCodeFeature *)f messageString];
        [self performSelectorOnMainThread:@selector(found:) withObject:t ?: @"" waitUntilDone:NO];
    }
}
- (void)found:(NSString *)t { [self text:t from:@"album"]; }
@end

@interface TFApp : UIResponder <UIApplicationDelegate>
@property (strong, nonatomic) UIWindow *window;
@end
@implementation TFApp
- (BOOL)application:(UIApplication *)a didFinishLaunchingWithOptions:(NSDictionary *)o
{
    self.window = [[UIWindow alloc] initWithFrame:[UIScreen mainScreen].bounds];
    self.window.rootViewController = [TFMain new];
    [self.window makeKeyAndVisible];
    return YES;
}
@end

int main(int argc, char *argv[])
{
    @autoreleasepool { return UIApplicationMain(argc, argv, nil, @"TFApp"); }
}
