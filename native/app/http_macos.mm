// The HTTP transport on NSURLSession (nothing to install). It keeps the contract in core/http.h: redirects are never followed
// (the Authorization header must not follow one somewhere else), uploads stream from a file with progress, the response is
// capped, and the timeouts are honored.
#import <Foundation/Foundation.h>

#include <algorithm>
#include <cctype>

#include "http_factory.h"

@interface PSHttpState : NSObject <NSURLSessionDataDelegate, NSURLSessionTaskDelegate>
@property(nonatomic) ps::HttpResponse* out;
@property(nonatomic) const ps::HttpRequest* req;
@property(nonatomic, strong) dispatch_semaphore_t done;
@property(nonatomic) uint64_t expected;
@property(nonatomic) BOOL too_big;
@end

@implementation PSHttpState

- (void)URLSession:(NSURLSession*)session task:(NSURLSessionTask*)task
    willPerformHTTPRedirection:(NSHTTPURLResponse*)response newRequest:(NSURLRequest*)request
             completionHandler:(void (^)(NSURLRequest*))completionHandler {
    completionHandler(nil);                                   // do not follow: the 3xx answer itself is what the caller gets
}

- (void)URLSession:(NSURLSession*)session task:(NSURLSessionTask*)task didSendBodyData:(int64_t)bytesSent
    totalBytesSent:(int64_t)totalBytesSent totalBytesExpectedToSend:(int64_t)totalBytesExpectedToSend {
    if (_req->progress && totalBytesExpectedToSend > 0) _req->progress(uint64_t(totalBytesSent), uint64_t(totalBytesExpectedToSend));
}

- (void)URLSession:(NSURLSession*)session dataTask:(NSURLSessionDataTask*)task didReceiveResponse:(NSURLResponse*)response
 completionHandler:(void (^)(NSURLSessionResponseDisposition))completionHandler {
    if ([response isKindOfClass:[NSHTTPURLResponse class]]) {
        NSHTTPURLResponse* h = (NSHTTPURLResponse*)response;
        _out->status = int(h.statusCode);
        [h.allHeaderFields enumerateKeysAndObjectsUsingBlock:^(id k, id v, BOOL*) {
            std::string key = [[NSString stringWithFormat:@"%@", k] UTF8String];
            for (char& c : key) c = char(std::tolower(static_cast<unsigned char>(c)));
            _out->headers[key] = [[NSString stringWithFormat:@"%@", v] UTF8String];
        }];
    }
    _expected = response.expectedContentLength > 0 ? uint64_t(response.expectedContentLength) : 0;
    completionHandler(NSURLSessionResponseAllow);
}

- (void)URLSession:(NSURLSession*)session dataTask:(NSURLSessionDataTask*)task didReceiveData:(NSData*)data {
    if (_out->body.size() + data.length > _req->max_response_bytes) {
        _too_big = YES;
        [task cancel];
        return;
    }
    _out->body.append(static_cast<const char*>(data.bytes), data.length);
    if (_req->on_receive) _req->on_receive(_out->body.size(), _expected);
}

- (void)URLSession:(NSURLSession*)session task:(NSURLSessionTask*)task didCompleteWithError:(NSError*)error {
    if (_too_big) {
        _out->status = 0; _out->body.clear(); _out->error = "the response was larger than expected";
    } else if (error) {
        _out->status = 0; _out->body.clear();
        if (error.code == NSURLErrorTimedOut) _out->error = "the server didn't answer in time";
        else _out->error = error.localizedDescription.UTF8String ? error.localizedDescription.UTF8String : "the request failed";
    }
    dispatch_semaphore_signal(_done);
}
@end

namespace ps {
namespace {

class MacHttp : public Http {
public:
    HttpResponse send(const HttpRequest& req) override {
        HttpResponse out;
        @autoreleasepool {
            NSURL* url = [NSURL URLWithString:[NSString stringWithUTF8String:req.url.c_str()]];
            if (!url || !url.scheme) { out.error = "invalid URL"; return out; }
            NSMutableURLRequest* r = [NSMutableURLRequest requestWithURL:url];
            r.HTTPMethod = [NSString stringWithUTF8String:req.method.c_str()];
            r.timeoutInterval = req.timeout_seconds;                  // how long the connection may be silent
            r.HTTPShouldHandleCookies = NO;
            r.cachePolicy = NSURLRequestReloadIgnoringLocalCacheData;
            for (auto& h : req.headers)
                [r setValue:[NSString stringWithUTF8String:h.second.c_str()] forHTTPHeaderField:[NSString stringWithUTF8String:h.first.c_str()]];

            NSURLSessionConfiguration* cfg = [NSURLSessionConfiguration ephemeralSessionConfiguration];
            cfg.timeoutIntervalForRequest = req.timeout_seconds;
            cfg.timeoutIntervalForResource = 6 * 3600;                // a long upload is fine as long as data keeps moving
            cfg.HTTPCookieStorage = nil;
            cfg.URLCredentialStorage = nil;
            cfg.URLCache = nil;
            PSHttpState* st = [PSHttpState new];
            st.out = &out; st.req = &req; st.done = dispatch_semaphore_create(0);
            NSOperationQueue* q = [NSOperationQueue new];
            q.maxConcurrentOperationCount = 1;                        // delegate calls arrive in order
            NSURLSession* session = [NSURLSession sessionWithConfiguration:cfg delegate:st delegateQueue:q];

            NSURLSessionTask* task = nil;
            if (!req.body_file.empty()) {
                NSURL* f = [NSURL fileURLWithPath:[NSString stringWithUTF8String:req.body_file.c_str()]];
                if (![[NSFileManager defaultManager] isReadableFileAtPath:f.path]) {
                    out.error = "couldn't read " + req.body_file;
                    [session invalidateAndCancel];
                    return out;
                }
                task = [session uploadTaskWithRequest:r fromFile:f];
            } else if (!req.body.empty()) {
                task = [session uploadTaskWithRequest:r fromData:[NSData dataWithBytes:req.body.data() length:req.body.size()]];
            } else {
                task = [session dataTaskWithRequest:r];
            }
            [task resume];
            dispatch_semaphore_wait(st.done, DISPATCH_TIME_FOREVER);
            [session finishTasksAndInvalidate];
        }
        return out;
    }
};

}  // namespace

std::unique_ptr<Http> make_http() { return std::make_unique<MacHttp>(); }

}  // namespace ps
