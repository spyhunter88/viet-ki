// macOS half of the update check. See Update.h for why this shell only checks
// and never replaces its own bundle.
#import <Cocoa/Cocoa.h>

#include <sys/sysctl.h>

#include <ctime>
#include <string>

#include "Update.h"
#include "app.h"

namespace vietki::mac {

namespace {

bool g_busy = false;   // main queue only

NSString *toNS(const std::string& s) {
  return [NSString stringWithUTF8String:s.c_str()];
}

std::string fromNS(NSString *s) {
  return s ? std::string(s.UTF8String) : std::string();
}

void openUrl(const std::string& url) {
  if (url.empty()) return;
  NSURL *u = [NSURL URLWithString:toNS(url)];
  if (u) [NSWorkspace.sharedWorkspace openURL:u];
}

// True when this process is an x86_64 binary running on Apple Silicon through
// Rosetta. The machine is then an arm64 one and should be offered the arm64
// build, not the one it happens to be emulating.
bool runningTranslated() {
  int translated = 0;
  size_t size = sizeof(translated);
  if (sysctlbyname("sysctl.proc_translated", &translated, &size, nullptr, 0) != 0)
    return false;   // the key does not exist on Intel Macs
  return translated == 1;
}

// The offer alert. Runs on the main queue.
void presentOffer(const vietki::update::Release& release, int assetIndex) {
  NSAlert *alert = [[NSAlert alloc] init];
  alert.alertStyle = NSAlertStyleInformational;
  alert.messageText =
      toNS("Đã có VietKi " + (release.title.empty() ? release.tag : release.title));
  std::string body = "Bạn đang dùng bản " + runningVersionString() + ".";
  if (!release.notes.empty()) {
    // Keep the alert a readable size; the full notes are on the page the button
    // opens anyway.
    std::string notes = release.notes;
    if (notes.size() > 800) notes = notes.substr(0, 800) + "…";
    body += "\n\n" + notes;
  }
  alert.informativeText = toNS(body);
  [alert addButtonWithTitle:@"Tải bản mới"];
  [alert addButtonWithTitle:@"Bỏ qua bản này"];
  [alert addButtonWithTitle:@"Để sau"];

  const NSModalResponse response = [alert runModal];
  if (response == NSAlertFirstButtonReturn) {
    // Straight to the .dmg when the release published one for this Mac,
    // otherwise to the release page so the user can pick.
    const std::string url =
        assetIndex >= 0 ? release.assets[(size_t)assetIndex].url
                        : (release.pageUrl.empty() ? vietki::update::releasesPageUrl()
                                                   : release.pageUrl);
    openUrl(url);
  } else if (response == NSAlertSecondButtonReturn) {
    AppConfig& cfg = state().config;
    cfg.updateSkipVersion = release.tag;
    saveConfig(cfg);
  }
}

void handleResponse(NSData *data, NSURLResponse *response, NSError *error,
                    bool userInitiated) {
  g_busy = false;

  std::string problem;
  if (error) {
    problem = "Không kết nối được tới GitHub: " + fromNS(error.localizedDescription);
  } else if (![response isKindOfClass:NSHTTPURLResponse.class]) {
    problem = "Phản hồi từ GitHub không hợp lệ.";
  } else {
    const long status = (long)((NSHTTPURLResponse *)response).statusCode;
    if (status == 403) {
      // Unauthenticated API calls are capped at 60/hour per IP.
      problem =
          "GitHub đang tạm giới hạn số lần kiểm tra (403). Thử lại sau ít phút.";
    } else if (status != 200) {
      problem = "Máy chủ trả về mã " + std::to_string(status) + ".";
    }
  }

  vietki::update::Release release;
  if (problem.empty()) {
    std::string body((const char *)data.bytes, data.length);
    release = vietki::update::parseReleaseJson(body);
    if (!release.valid)
      problem = "Không đọc được thông tin bản phát hành từ GitHub.";
  }

  if (!problem.empty()) {
    if (userInitiated) {
      NSAlert *alert = [[NSAlert alloc] init];
      alert.alertStyle = NSAlertStyleWarning;
      alert.messageText = @"Không kiểm tra được bản cập nhật";
      alert.informativeText = toNS(problem);
      [alert runModal];
    }
    return;
  }

  // Only a check that actually reached GitHub resets the clock, so a Mac that
  // was offline retries instead of going quiet for a day.
  AppConfig& cfg = state().config;
  cfg.updateLastCheck = (long long)time(nullptr);
  saveConfig(cfg);

  if (!vietki::update::shouldOffer(release, runningVersion(), cfg.updateSkipVersion)) {
    if (userInitiated) {
      NSAlert *alert = [[NSAlert alloc] init];
      alert.alertStyle = NSAlertStyleInformational;
      alert.messageText = @"VietKi đã là bản mới nhất";
      alert.informativeText =
          toNS("Bạn đang dùng bản " + runningVersionString() + ".");
      [alert runModal];
    }
    return;
  }
  presentOffer(release, vietki::update::pickAsset(release, updateTarget()));
}

} // namespace

vietki::update::Version runningVersion() {
  static vietki::update::Version cached = [] {
    NSString *text = NSBundle.mainBundle.infoDictionary[@"CFBundleShortVersionString"];
    return vietki::update::parseVersion(fromNS(text));
  }();
  return cached;
}

std::string runningVersionString() {
  const vietki::update::Version v = runningVersion();
  if (!v.valid) return "0.0.0";
  return std::to_string(v.major) + "." + std::to_string(v.minor) + "." +
         std::to_string(v.patch);
}

vietki::update::Target updateTarget() {
  vietki::update::Target t;
  t.os = vietki::update::Os::MacOS;
#if defined(__arm64__) || defined(__aarch64__)
  t.arch = vietki::update::Arch::Arm64;
#else
  t.arch = runningTranslated() ? vietki::update::Arch::Arm64
                               : vietki::update::Arch::X64;
#endif
  return t;
}

bool updateCheckInProgress() { return g_busy; }

void startUpdateCheck(bool userInitiated) {
  if (g_busy) return;
  g_busy = true;

  NSURL *url = [NSURL URLWithString:toNS(vietki::update::latestReleaseUrl())];
  NSMutableURLRequest *request = [NSMutableURLRequest requestWithURL:url];
  request.timeoutInterval = 20;
  // GitHub rejects API requests that arrive without a User-Agent.
  [request setValue:toNS("VietKi/" + runningVersionString())
      forHTTPHeaderField:@"User-Agent"];
  [request setValue:@"application/vnd.github+json" forHTTPHeaderField:@"Accept"];
  [request setValue:@"2022-11-28" forHTTPHeaderField:@"X-GitHub-Api-Version"];

  NSURLSessionDataTask *task = [NSURLSession.sharedSession
      dataTaskWithRequest:request
        completionHandler:^(NSData *data, NSURLResponse *response, NSError *error) {
          // The completion handler runs on a background queue; everything below
          // touches AppConfig and AppKit, both of which belong to the main one.
          dispatch_async(dispatch_get_main_queue(), ^{
            handleResponse(data, response, error, userInitiated);
          });
        }];
  [task resume];
}

void maybeStartDailyUpdateCheck() {
  const AppConfig& cfg = state().config;
  if (!cfg.updateCheck) return;
  constexpr long long kOneDay = 24 * 60 * 60;
  if ((long long)time(nullptr) - cfg.updateLastCheck < kOneDay) return;
  startUpdateCheck(false);
}

void openRepoPage() { openUrl(vietki::update::repoUrl()); }

} // namespace vietki::mac
