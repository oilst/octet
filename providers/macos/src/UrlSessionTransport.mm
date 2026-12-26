#include "octet/macos/UrlSessionTransport.h"
#include <algorithm>
#include <cctype>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <string>
#include <thread>
#import <Foundation/Foundation.h>

namespace octet {
namespace {

/// The longest time without new data. The API sends a sign of life while the model thinks.
constexpr NSTimeInterval kIdleSeconds = 60.0;
/// The longest wait for the end of a session. It is usually shorter than a millisecond.
constexpr std::chrono::seconds kEndPatience{2};

/// The queue of the session fills it, and the thread of the request empties it.
struct Transfer {
    std::mutex mutex;
    std::condition_variable changed;
    HttpResponse response;
    std::string data;
    bool finished = false;
    bool cancelled = false;
    bool invalid = false; // the delegate got its last call
};

std::string toText(NSString* text) {
    return text != nil && text.UTF8String != nullptr ? text.UTF8String : "";
}

NSString* toNSString(const std::string& text) {
    NSString* result = [[NSString alloc] initWithBytes:text.data()
                                                length:text.size()
                                              encoding:NSUTF8StringEncoding];
    return result != nil ? result : @"";
}

std::string describe(NSError* error) {
    if ([error.domain isEqualToString:NSPOSIXErrorDomain] && (error.code == EPERM || error.code == EACCES))
        return "The host blocks the access to the network. Use a different host, or the standalone app.";
    if (![error.domain isEqualToString:NSURLErrorDomain])
        return "The connection failed. Reason: " + toText(error.localizedDescription);
    switch (error.code) {
    case NSURLErrorNotConnectedToInternet:
        return "The computer has no connection to the internet.";
    case NSURLErrorTimedOut:
        return "The server did not answer in time.";
    case NSURLErrorCannotFindHost:
    case NSURLErrorDNSLookupFailed:
        return "GrooveLM cannot find the server. The computer can have no connection to the internet, or the host "
               "can block the access to the network.";
    case NSURLErrorCannotConnectToHost:
        return "GrooveLM cannot connect to the server.";
    case NSURLErrorNetworkConnectionLost:
        return "The connection stopped before the answer was complete.";
    default:
        return "The connection failed. Reason: " + toText(error.localizedDescription);
    }
}

} // namespace
} // namespace octet

@interface OctetTransferDelegate : NSObject <NSURLSessionDataDelegate>
- (instancetype)initWithTransfer:(std::shared_ptr<octet::Transfer>)transfer;
@end

@implementation OctetTransferDelegate {
    std::shared_ptr<octet::Transfer> _transfer;
}

- (instancetype)initWithTransfer:(std::shared_ptr<octet::Transfer>)transfer {
    if ((self = [super init]))
        _transfer = std::move(transfer);
    return self;
}

- (void)URLSession:(NSURLSession*)session
          dataTask:(NSURLSessionDataTask*)task
    didReceiveResponse:(NSURLResponse*)response
     completionHandler:(void (^)(NSURLSessionResponseDisposition))completionHandler {
    if ([response isKindOfClass:[NSHTTPURLResponse class]]) {
        NSHTTPURLResponse* http = (NSHTTPURLResponse*)response;
        const std::lock_guard lock(_transfer->mutex);
        _transfer->response.status = static_cast<int>(http.statusCode);
        for (NSString* name in http.allHeaderFields)
            _transfer->response.headers.emplace_back(
                octet::toText(name.lowercaseString),
                octet::toText([NSString stringWithFormat:@"%@", http.allHeaderFields[name]]));
    }
    completionHandler(NSURLSessionResponseAllow);
}

- (void)URLSession:(NSURLSession*)session dataTask:(NSURLSessionDataTask*)task didReceiveData:(NSData*)data {
    const std::lock_guard lock(_transfer->mutex);
    _transfer->data.append(static_cast<const char*>(data.bytes), data.length);
    _transfer->changed.notify_all();
}

- (void)URLSession:(NSURLSession*)session task:(NSURLSessionTask*)task didCompleteWithError:(NSError*)error {
    const std::lock_guard lock(_transfer->mutex);
    if (error != nil) {
        _transfer->response.status = 0;
        _transfer->response.error = octet::describe(error);
    }
    _transfer->finished = true;
    _transfer->changed.notify_all();
}

- (void)URLSession:(NSURLSession*)session didBecomeInvalidWithError:(NSError*)error {
    const std::lock_guard lock(_transfer->mutex);
    _transfer->invalid = true;
    _transfer->changed.notify_all();
}

/// The headers have the key, so a redirect is an answer and not a new request.
- (void)URLSession:(NSURLSession*)session
                          task:(NSURLSessionTask*)task
    willPerformHTTPRedirection:(NSHTTPURLResponse*)response
                    newRequest:(NSURLRequest*)request
             completionHandler:(void (^)(NSURLRequest*))completionHandler {
    completionHandler(nil);
}

@end

namespace octet {
namespace {

/// Calls onData for each piece until the request ends or the user cancels it.
HttpResponse receive(Transfer& transfer, NSURLSessionTask* task,
                     const std::function<void(std::string_view)>& onData) {
    std::unique_lock lock(transfer.mutex);
    for (;;) {
        transfer.changed.wait(
            lock, [&] { return transfer.cancelled || transfer.finished || !transfer.data.empty(); });
        if (transfer.cancelled) {
            lock.unlock();
            [task cancel];
            return {0, "The request was cancelled.", {}};
        }
        if (transfer.data.empty())
            return transfer.response;
        const std::string data = std::exchange(transfer.data, {});
        lock.unlock();
        onData(data);
        lock.lock();
    }
}

/// Waits until the session does not use the delegate. A host can unload the plugin directly after the end of
/// a request, and a later call of the delegate, or its destruction by the session, would then crash the host.
/// `ownReferences` is the reference count of the delegate without the session. The system has no message for
/// the moment in which the session releases the delegate, so only the count shows it.
void waitForEnd(Transfer& transfer, CFTypeRef delegate, CFIndex ownReferences) {
    const auto deadline = std::chrono::steady_clock::now() + kEndPatience;
    {
        std::unique_lock lock(transfer.mutex);
        if (!transfer.changed.wait_until(lock, deadline, [&] { return transfer.invalid; }))
            return;
    }
    while (CFGetRetainCount(delegate) > ownReferences && std::chrono::steady_clock::now() < deadline)
        std::this_thread::sleep_for(std::chrono::microseconds(50));
}

} // namespace

HttpResponse UrlSessionTransport::send(const HttpRequest& request,
                                       const std::function<void(std::string_view)>& onData,
                                       CancelToken& token) {
    @autoreleasepool {
        NSURL* url = [NSURL URLWithString:toNSString(request.url)];
        if (url == nil)
            return {0, "The address of the server is not correct.", {}};
        NSMutableURLRequest* message = [NSMutableURLRequest requestWithURL:url];
        message.HTTPMethod = toNSString(request.method);
        message.timeoutInterval = kIdleSeconds;
        for (const auto& [name, value] : request.headers)
            [message setValue:toNSString(value) forHTTPHeaderField:toNSString(name)];
        if (!request.body.empty())
            message.HTTPBody = [NSData dataWithBytes:request.body.data() length:request.body.size()];

        // Ephemeral: nothing of the request or the answer goes to the disk.
        auto transfer = std::make_shared<Transfer>();
        // Without the attribute, the compiler can release the delegate before waitForEnd().
        NS_VALID_UNTIL_END_OF_SCOPE OctetTransferDelegate* delegate =
            [[OctetTransferDelegate alloc] initWithTransfer:transfer];
        const CFTypeRef reference = (__bridge CFTypeRef)delegate; // this type does not change the count
        const CFIndex ownReferences = CFGetRetainCount(reference);
        NSURLSessionDataTask* task = nil;
        @autoreleasepool { // it would else keep references to the delegate until the end of this function
            NSURLSession* session =
                [NSURLSession sessionWithConfiguration:NSURLSessionConfiguration.ephemeralSessionConfiguration
                                              delegate:delegate
                                         delegateQueue:nil];
            task = [session dataTaskWithRequest:message];
            [task resume];
            [session finishTasksAndInvalidate]; // after the task, the session releases the delegate
        }

        const CancelToken::Scope scope(token, [&] {
            {
                const std::lock_guard lock(transfer->mutex);
                transfer->cancelled = true;
            }
            transfer->changed.notify_all();
        });
        HttpResponse response = receive(*transfer, task, onData);
        waitForEnd(*transfer, reference, ownReferences);
        return response;
    }
}

} // namespace octet
