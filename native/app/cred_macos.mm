// The Buzzsprout API token in the Mac Keychain, as a generic password. Never in a file.
#import <Foundation/Foundation.h>
#import <Security/Security.h>

#include "http_factory.h"

namespace ps {
namespace credstore {
namespace {
NSDictionary* query_base() {
    return @{ (__bridge id)kSecClass: (__bridge id)kSecClassGenericPassword,
              (__bridge id)kSecAttrService: @"PodStudio",
              (__bridge id)kSecAttrAccount: @"Buzzsprout API token" };
}
}  // namespace

bool available() { return true; }

std::string load() {
    @autoreleasepool {
        NSMutableDictionary* q = [query_base() mutableCopy];
        q[(__bridge id)kSecReturnData] = @YES;
        q[(__bridge id)kSecMatchLimit] = (__bridge id)kSecMatchLimitOne;
        CFTypeRef out = nullptr;
        if (SecItemCopyMatching((__bridge CFDictionaryRef)q, &out) != errSecSuccess || !out) return "";
        NSData* d = (__bridge_transfer NSData*)out;
        return std::string(static_cast<const char*>(d.bytes), d.length);
    }
}

bool store(const std::string& token) {
    @autoreleasepool {
        NSData* data = [NSData dataWithBytes:token.data() length:token.size()];
        NSDictionary* update = @{ (__bridge id)kSecValueData: data };
        OSStatus s = SecItemUpdate((__bridge CFDictionaryRef)query_base(), (__bridge CFDictionaryRef)update);
        if (s == errSecItemNotFound) {
            NSMutableDictionary* add = [query_base() mutableCopy];
            add[(__bridge id)kSecValueData] = data;
            s = SecItemAdd((__bridge CFDictionaryRef)add, nullptr);
        }
        return s == errSecSuccess;
    }
}

void clear() { SecItemDelete((__bridge CFDictionaryRef)query_base()); }

}  // namespace credstore
}  // namespace ps
