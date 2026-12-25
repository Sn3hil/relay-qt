#include "platform/PlatformIntegration.h"
#include "core/Log.h"

#include <QGuiApplication>
#include <QWindow>

#import <AppKit/AppKit.h>
#import <Foundation/Foundation.h>
#import <IOKit/pwr_mgt/IOPMLib.h>
#import <Security/Security.h>

namespace relay::platform {
namespace {

constexpr auto kKeychainService = "dev.relay.client";

/// Returns true only when the running binary carries a non-ad-hoc signing identity
/// with a stable TeamIdentifier. Legacy login-keychain ACLs bind ad-hoc builds to
/// their volatile cdhash, triggering macOS password prompts after every rebuild/update.
bool hasStableSigningIdentity() {
    SecCodeRef code = nullptr;
    if (SecCodeCopySelf(kSecCSDefaultFlags, &code) != errSecSuccess || !code) {
        return false;
    }
    SecStaticCodeRef staticCode = nullptr;
    const OSStatus staticStatus = SecCodeCopyStaticCode(code, kSecCSDefaultFlags, &staticCode);
    CFRelease(code);
    if (staticStatus != errSecSuccess || !staticCode) {
        return false;
    }

    CFDictionaryRef info = nullptr;
    const OSStatus infoStatus =
        SecCodeCopySigningInformation(staticCode, kSecCSSigningInformation, &info);
    CFRelease(staticCode);
    if (infoStatus != errSecSuccess || !info) {
        return false;
    }

    bool stable = false;
    const auto *flagsVal = static_cast<CFNumberRef>(CFDictionaryGetValue(info, kSecCodeInfoFlags));
    int64_t flags = 0;
    const bool isAdhoc = flagsVal && CFGetTypeID(flagsVal) == CFNumberGetTypeID() &&
                         CFNumberGetValue(flagsVal, kCFNumberSInt64Type, &flags) &&
                         ((static_cast<uint64_t>(flags) & kSecCodeSignatureAdhoc) != 0);
    if (!isAdhoc) {
        const auto *teamId =
            static_cast<CFStringRef>(CFDictionaryGetValue(info, kSecCodeInfoTeamIdentifier));
        stable = teamId && CFGetTypeID(teamId) == CFStringGetTypeID() &&
                 CFStringGetLength(teamId) > 0;
    }
    CFRelease(info);
    return stable;
}

class MacKeychainStore final : public relay::core::SecretStore {
public:
    QString backendName() const override { return QStringLiteral("macOS Keychain"); }
    bool isPersistent() const override { return true; }

    std::optional<QString> readSecret(const QString &key, QString *errorOut) override {
        if (errorOut) errorOut->clear();
        @autoreleasepool {
            const QByteArray keyUtf8 = key.toUtf8();
            NSString *nsKey = [[NSString alloc] initWithBytes:keyUtf8.constData()
                                                       length:static_cast<NSUInteger>(keyUtf8.size())
                                                     encoding:NSUTF8StringEncoding];
            NSString *nsService = [NSString stringWithUTF8String:kKeychainService];
            NSDictionary *query = @{
                (__bridge id)kSecClass: (__bridge id)kSecClassGenericPassword,
                (__bridge id)kSecAttrService: nsService,
                (__bridge id)kSecAttrAccount: nsKey,
                (__bridge id)kSecReturnData: @YES,
                (__bridge id)kSecMatchLimit: (__bridge id)kSecMatchLimitOne,
            };

            CFTypeRef result = nullptr;
            const OSStatus status = SecItemCopyMatching((__bridge CFDictionaryRef)query, &result);
            if (status == errSecItemNotFound) {
                return std::nullopt;
            }
            if (status != errSecSuccess || !result) {
                if (errorOut) *errorOut = QStringLiteral("Keychain read error: %1").arg(status);
                if (result) CFRelease(result);
                return std::nullopt;
            }

            if (CFGetTypeID(result) != CFDataGetTypeID()) {
                if (errorOut) *errorOut = QStringLiteral("Keychain read error: unexpected item type");
                CFRelease(result);
                return std::nullopt;
            }
            auto *cfData = static_cast<CFDataRef>(result);
            QString secret = QString::fromUtf8(
                reinterpret_cast<const char *>(CFDataGetBytePtr(cfData)),
                static_cast<int>(CFDataGetLength(cfData)));
            CFRelease(result);
            return secret;
        }
    }

    bool writeSecret(const QString &key, const QString &value, QString *errorOut) override {
        if (errorOut) errorOut->clear();
        @autoreleasepool {
            const QByteArray keyUtf8 = key.toUtf8();
            NSString *nsKey = [[NSString alloc] initWithBytes:keyUtf8.constData()
                                                       length:static_cast<NSUInteger>(keyUtf8.size())
                                                     encoding:NSUTF8StringEncoding];
            NSString *nsService = [NSString stringWithUTF8String:kKeychainService];
            const QByteArray utf8 = value.toUtf8();
            NSData *nsData = [NSData dataWithBytes:utf8.constData() length:static_cast<NSUInteger>(utf8.size())];

            NSDictionary *query = @{
                (__bridge id)kSecClass: (__bridge id)kSecClassGenericPassword,
                (__bridge id)kSecAttrService: nsService,
                (__bridge id)kSecAttrAccount: nsKey,
            };
            NSDictionary *attrsToUpdate = @{
                (__bridge id)kSecValueData: nsData,
            };
            OSStatus status = SecItemUpdate((__bridge CFDictionaryRef)query,
                                            (__bridge CFDictionaryRef)attrsToUpdate);
            if (status == errSecItemNotFound) {
                NSDictionary *item = @{
                    (__bridge id)kSecClass: (__bridge id)kSecClassGenericPassword,
                    (__bridge id)kSecAttrService: nsService,
                    (__bridge id)kSecAttrAccount: nsKey,
                    (__bridge id)kSecValueData: nsData,
                };
                status = SecItemAdd((__bridge CFDictionaryRef)item, nullptr);
            }
            if (status != errSecSuccess) {
                if (errorOut) *errorOut = QStringLiteral("Keychain write error: %1").arg(status);
                return false;
            }
            return true;
        }
    }

    bool deleteSecret(const QString &key, QString *errorOut) override {
        if (errorOut) errorOut->clear();
        @autoreleasepool {
            const QByteArray keyUtf8 = key.toUtf8();
            NSString *nsKey = [[NSString alloc] initWithBytes:keyUtf8.constData()
                                                       length:static_cast<NSUInteger>(keyUtf8.size())
                                                     encoding:NSUTF8StringEncoding];
            NSString *nsService = [NSString stringWithUTF8String:kKeychainService];
            NSDictionary *query = @{
                (__bridge id)kSecClass: (__bridge id)kSecClassGenericPassword,
                (__bridge id)kSecAttrService: nsService,
                (__bridge id)kSecAttrAccount: nsKey,
            };
            const OSStatus status = SecItemDelete((__bridge CFDictionaryRef)query);
            if (status != errSecSuccess && status != errSecItemNotFound) {
                if (errorOut) *errorOut = QStringLiteral("Keychain delete error: %1").arg(status);
                return false;
            }
            return true;
        }
    }
};

class MacPlatform final : public PlatformIntegration {
public:
    ~MacPlatform() override { setPlaybackIdleInhibited(false); }

    std::shared_ptr<relay::core::SecretStore> createSecretStore() override {
        if (hasStableSigningIdentity()) {
            qCInfo(relayPlatform) << "Using macOS Keychain for signed build";
            return std::make_shared<MacKeychainStore>();
        }
        qCInfo(relayPlatform)
            << "Ad-hoc/unsigned macOS build detected; using private 0600 file secret store";
        return std::make_shared<relay::core::FileSecretStore>();
    }

    void setPlaybackIdleInhibited(bool inhibited) override {
        if (inhibited && !hasAssertion_) {
            const IOReturn rc = IOPMAssertionCreateWithName(
                kIOPMAssertionTypePreventUserIdleDisplaySleep,
                kIOPMAssertionLevelOn,
                CFSTR("relay-qt video playback"),
                &assertionId_);
            hasAssertion_ = (rc == kIOReturnSuccess);
        } else if (!inhibited && hasAssertion_) {
            IOPMAssertionRelease(assertionId_);
            hasAssertion_ = false;
            assertionId_ = 0;
        }
    }

    void configureWindow(QWindow *window) override {
        if (!window) return;
        if (QGuiApplication::platformName() != QLatin1String("cocoa")) return;
        @autoreleasepool {
            const WId wid = window->winId();
            if (!wid) return;
            id obj = reinterpret_cast<id>(wid);
            if (![obj isKindOfClass:[NSView class]]) return;
            NSView *view = static_cast<NSView *>(obj);
            NSWindow *nsWindow = view.window;
            if (!nsWindow) return;

            nsWindow.titlebarAppearsTransparent = YES;
            nsWindow.titleVisibility = NSWindowTitleHidden;
            if (@available(macOS 11.0, *)) {
                nsWindow.titlebarSeparatorStyle = NSTitlebarSeparatorStyleNone;
            }
            nsWindow.opaque = NO;
            nsWindow.backgroundColor = [NSColor clearColor];
            nsWindow.movableByWindowBackground = NO;

            static const NSWindowButton kButtons[] = {
                NSWindowCloseButton,
                NSWindowMiniaturizeButton,
                NSWindowZoomButton,
            };
            for (NSWindowButton btn : kButtons) {
                if (NSButton *nsBtn = [nsWindow standardWindowButton:btn]) {
                    nsBtn.hidden = NO;
                    nsBtn.alphaValue = 1.0;
                }
            }
        }
    }

private:
    IOPMAssertionID assertionId_ = 0;
    bool hasAssertion_ = false;
};

}

std::unique_ptr<PlatformIntegration> createPlatformIntegration() {
    return std::make_unique<MacPlatform>();
}

}
