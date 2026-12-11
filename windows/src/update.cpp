// Windows half of the update path: WinHTTP, SHA-256, and the binary swap.
// See update.h for why there is no helper script.
#include "update.h"

#include <bcrypt.h>
#include <commctrl.h>
#include <shellapi.h>
#include <winhttp.h>

#include <algorithm>
#include <atomic>
#include <ctime>
#include <functional>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "app.h"
#include "resource.h"

namespace vietki::win {

namespace {

using vietki::update::Asset;
using vietki::update::Release;
using vietki::update::Version;

// Messages the download worker posts back to the update dialog.
constexpr UINT WM_UPDATE_PROGRESS = WM_APP + 20;  // wParam = percent, or -1
constexpr UINT WM_UPDATE_FINISHED = WM_APP + 21;  // lParam = new std::wstring*

constexpr wchar_t kUpdateDirName[] = L"update-tmp";
// A release payload is a few kilobytes; anything past this is not an answer we
// asked for and is dropped rather than buffered.
constexpr long long kMaxApiResponse = 4LL * 1024 * 1024;
constexpr long long kMaxDownload = 256LL * 1024 * 1024;

std::wstring utf8ToWide(const std::string& s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
    std::wstring w(n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), w.data(), n);
    return w;
}

std::string wideToUtf8(const std::wstring& w) {
    if (w.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), nullptr, 0,
                                nullptr, nullptr);
    std::string s(n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), s.data(), n, nullptr,
                        nullptr);
    return s;
}

std::wstring exePath() {
    wchar_t path[MAX_PATH] = {};
    DWORD n = GetModuleFileNameW(nullptr, path, MAX_PATH);
    return std::wstring(path, n);
}

// Where VietKi keeps its files. Derived from configPath() rather than recomputed
// so there is one answer to "where does VietKi live" even if that ever moves.
std::wstring appDir() {
    std::wstring cfg = configPath();
    size_t slash = cfg.find_last_of(L"\\/");
    return slash == std::wstring::npos ? L"." : cfg.substr(0, slash);
}

std::wstring updateDir() { return appDir() + L"\\" + kUpdateDirName; }

std::wstring fileName(const std::wstring& path) {
    size_t slash = path.find_last_of(L"\\/");
    return slash == std::wstring::npos ? path : path.substr(slash + 1);
}

// Delete a directory and everything under it, best effort. Only ever called on
// our own scratch directory.
void removeTree(const std::wstring& dir) {
    WIN32_FIND_DATAW fd = {};
    HANDLE h = FindFirstFileW((dir + L"\\*").c_str(), &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            std::wstring name = fd.cFileName;
            if (name == L"." || name == L"..") continue;
            std::wstring full = dir + L"\\" + name;
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) removeTree(full);
            else DeleteFileW(full.c_str());
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    RemoveDirectoryW(dir.c_str());
}

// --------------------------------------------------------------------------
// HTTP
// --------------------------------------------------------------------------

// Called with every chunk of the body; returning false aborts the transfer.
using Sink = std::function<bool(const void*, DWORD)>;
// (received, total) — total is 0 when the server sent no Content-Length.
using Progress = std::function<void(long long, long long)>;

struct HandleCloser {
    HINTERNET h = nullptr;
    ~HandleCloser() { if (h) WinHttpCloseHandle(h); }
};

std::wstring httpStatusMessage(DWORD status) {
    switch (status) {
        case 403:
            // Unauthenticated API calls are limited to 60 per hour per IP, which
            // a shared/NAT address can exhaust without this machine doing
            // anything unusual.
            return L"GitHub đang tạm giới hạn số lần kiểm tra (403). "
                   L"Hãy thử lại sau ít phút.";
        case 404:
            return L"Không tìm thấy bản phát hành nào trên GitHub (404).";
        default:
            return L"Máy chủ trả về mã " + std::to_wstring(status) + L".";
    }
}

bool httpGet(const std::wstring& url, const Sink& sink, const Progress& progress,
             long long maxBytes, DWORD receiveTimeoutMs, std::wstring& error) {
    URL_COMPONENTS uc = {};
    uc.dwStructSize = sizeof(uc);
    uc.dwSchemeLength = (DWORD)-1;
    uc.dwHostNameLength = (DWORD)-1;
    uc.dwUrlPathLength = (DWORD)-1;
    uc.dwExtraInfoLength = (DWORD)-1;
    if (!WinHttpCrackUrl(url.c_str(), 0, 0, &uc)) {
        error = L"Địa chỉ tải không hợp lệ.";
        return false;
    }
    // Plain HTTP is refused outright: this path ends in replacing the binary
    // that reads every keystroke, so it is never worth doing over a connection
    // anyone on the way can rewrite.
    if (uc.nScheme != INTERNET_SCHEME_HTTPS) {
        error = L"Chỉ chấp nhận địa chỉ HTTPS.";
        return false;
    }
    const std::wstring host(uc.lpszHostName, uc.dwHostNameLength);
    std::wstring path(uc.lpszUrlPath, uc.dwUrlPathLength);
    if (uc.dwExtraInfoLength) path.append(uc.lpszExtraInfo, uc.dwExtraInfoLength);

    // GitHub rejects API requests without a User-Agent, so it is not optional.
    const std::wstring agent = L"VietKi/" + runningVersionString();
    HandleCloser session{WinHttpOpen(agent.c_str(),
                                     WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                                     WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS,
                                     0)};
    if (!session.h) {
        // WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY needs Windows 8.1 or newer.
        session.h = WinHttpOpen(agent.c_str(), WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                                WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    }
    if (!session.h) {
        error = L"Không khởi tạo được kết nối mạng.";
        return false;
    }
    WinHttpSetTimeouts(session.h, 8000, 8000, 15000, (int)receiveTimeoutMs);

    HandleCloser connect{WinHttpConnect(session.h, host.c_str(), uc.nPort, 0)};
    if (!connect.h) {
        error = L"Không kết nối được tới " + host + L".";
        return false;
    }
    HandleCloser request{WinHttpOpenRequest(connect.h, L"GET", path.c_str(), nullptr,
                                            WINHTTP_NO_REFERER,
                                            WINHTTP_DEFAULT_ACCEPT_TYPES,
                                            WINHTTP_FLAG_SECURE)};
    if (!request.h) {
        error = L"Không tạo được yêu cầu tới " + host + L".";
        return false;
    }
    // The default redirect policy already follows the https -> https hop from
    // github.com to objects.githubusercontent.com that asset downloads take,
    // while still refusing a downgrade to http. Left alone deliberately.
    const wchar_t kHeaders[] = L"Accept: application/vnd.github+json\r\n"
                               L"X-GitHub-Api-Version: 2022-11-28\r\n";
    if (!WinHttpSendRequest(request.h, kHeaders, (DWORD)-1, WINHTTP_NO_REQUEST_DATA,
                            0, 0, 0) ||
        !WinHttpReceiveResponse(request.h, nullptr)) {
        error = L"Không nhận được phản hồi từ " + host +
                L". Kiểm tra kết nối mạng rồi thử lại.";
        return false;
    }

    DWORD status = 0, size = sizeof(status);
    WinHttpQueryHeaders(request.h,
                        WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                        WINHTTP_HEADER_NAME_BY_INDEX, &status, &size,
                        WINHTTP_NO_HEADER_INDEX);
    if (status != 200) {
        error = httpStatusMessage(status);
        return false;
    }

    long long total = 0;
    DWORD contentLength = 0;
    size = sizeof(contentLength);
    if (WinHttpQueryHeaders(request.h,
                            WINHTTP_QUERY_CONTENT_LENGTH | WINHTTP_QUERY_FLAG_NUMBER,
                            WINHTTP_HEADER_NAME_BY_INDEX, &contentLength, &size,
                            WINHTTP_NO_HEADER_INDEX)) {
        total = contentLength;
    }
    if (total > maxBytes) {
        error = L"Tệp tải về lớn bất thường, đã dừng.";
        return false;
    }

    std::vector<char> buffer(64 * 1024);
    long long received = 0;
    for (;;) {
        DWORD available = 0;
        if (!WinHttpQueryDataAvailable(request.h, &available)) {
            error = L"Mất kết nối khi đang tải.";
            return false;
        }
        if (available == 0) break;
        while (available > 0) {
            DWORD want = (DWORD)std::min<size_t>(buffer.size(), available);
            DWORD got = 0;
            if (!WinHttpReadData(request.h, buffer.data(), want, &got)) {
                error = L"Mất kết nối khi đang tải.";
                return false;
            }
            if (got == 0) break;
            received += got;
            if (received > maxBytes) {
                error = L"Tệp tải về lớn bất thường, đã dừng.";
                return false;
            }
            if (!sink(buffer.data(), got)) {
                error = L"Đã huỷ.";
                return false;
            }
            if (progress) progress(received, total);
            available -= got;
        }
    }
    return true;
}

bool httpGetString(const std::wstring& url, std::string& body, std::wstring& error) {
    body.clear();
    return httpGet(
        url,
        [&body](const void* data, DWORD len) {
            body.append((const char*)data, len);
            return true;
        },
        nullptr, kMaxApiResponse, 30000, error);
}

// --------------------------------------------------------------------------
// Integrity
// --------------------------------------------------------------------------

// Lowercase hex SHA-256 of a file, via BCrypt so no third-party crypto is
// linked in. Returns false only on an I/O or CNG failure.
bool sha256File(const std::wstring& path, std::string& hexOut) {
    hexOut.clear();
    BCRYPT_ALG_HANDLE alg = nullptr;
    if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) != 0)
        return false;
    BCRYPT_HASH_HANDLE hash = nullptr;
    DWORD hashLen = 0, copied = 0;
    bool ok = BCryptGetProperty(alg, BCRYPT_HASH_LENGTH, (PUCHAR)&hashLen,
                                sizeof(hashLen), &copied, 0) == 0 &&
              BCryptCreateHash(alg, &hash, nullptr, 0, nullptr, 0, 0) == 0;
    if (ok) {
        HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                                  OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file == INVALID_HANDLE_VALUE) {
            ok = false;
        } else {
            std::vector<UCHAR> buffer(64 * 1024);
            for (;;) {
                DWORD got = 0;
                if (!ReadFile(file, buffer.data(), (DWORD)buffer.size(), &got, nullptr)) {
                    ok = false;
                    break;
                }
                if (got == 0) break;
                if (BCryptHashData(hash, buffer.data(), got, 0) != 0) {
                    ok = false;
                    break;
                }
            }
            CloseHandle(file);
        }
    }
    if (ok) {
        std::vector<UCHAR> digest(hashLen);
        ok = BCryptFinishHash(hash, digest.data(), hashLen, 0) == 0;
        if (ok) {
            static const char* kHex = "0123456789abcdef";
            for (UCHAR b : digest) {
                hexOut.push_back(kHex[b >> 4]);
                hexOut.push_back(kHex[b & 0x0F]);
            }
        }
    }
    if (hash) BCryptDestroyHash(hash);
    BCryptCloseAlgorithmProvider(alg, 0);
    return ok;
}

// Read a PE file's version resource. Used both on ourselves (to learn the
// running version) and on what we just downloaded — a file with no VietKi
// version resource in it is not a VietKi build, whatever it was named.
bool readFileIdentity(const std::wstring& path, Version& version,
                      std::wstring& productName) {
    DWORD ignored = 0;
    DWORD size = GetFileVersionInfoSizeW(path.c_str(), &ignored);
    if (!size) return false;
    std::vector<BYTE> block(size);
    if (!GetFileVersionInfoW(path.c_str(), 0, size, block.data())) return false;

    VS_FIXEDFILEINFO* fixed = nullptr;
    UINT fixedLen = 0;
    if (!VerQueryValueW(block.data(), L"\\", (void**)&fixed, &fixedLen) || !fixed)
        return false;
    version.major = (int)HIWORD(fixed->dwFileVersionMS);
    version.minor = (int)LOWORD(fixed->dwFileVersionMS);
    version.patch = (int)HIWORD(fixed->dwFileVersionLS);
    version.valid = true;

    productName.clear();
    struct LangCodePage { WORD language; WORD codePage; };
    LangCodePage* translations = nullptr;
    UINT translationBytes = 0;
    if (VerQueryValueW(block.data(), L"\\VarFileInfo\\Translation",
                       (void**)&translations, &translationBytes) &&
        translations && translationBytes >= sizeof(LangCodePage)) {
        wchar_t key[64];
        wsprintfW(key, L"\\StringFileInfo\\%04x%04x\\ProductName",
                  translations[0].language, translations[0].codePage);
        wchar_t* value = nullptr;
        UINT valueLen = 0;
        if (VerQueryValueW(block.data(), key, (void**)&value, &valueLen) && value)
            productName.assign(value, valueLen ? valueLen - 1 : 0);
    }
    return true;
}

// --------------------------------------------------------------------------
// Unpacking
// --------------------------------------------------------------------------

// Windows has shipped bsdtar as %SystemRoot%\System32\tar.exe since Windows 10
// 1803, and it reads .zip. Using it means no zip library and no COM shell
// automation (which pops its own progress window) for the archive case.
bool extractZip(const std::wstring& zipPath, const std::wstring& destDir,
                std::wstring& error) {
    wchar_t systemDir[MAX_PATH] = {};
    if (!GetSystemDirectoryW(systemDir, MAX_PATH)) {
        error = L"Không tìm được thư mục hệ thống.";
        return false;
    }
    const std::wstring tar = std::wstring(systemDir) + L"\\tar.exe";
    if (GetFileAttributesW(tar.c_str()) == INVALID_FILE_ATTRIBUTES) {
        error = L"Windows này không có tar.exe để giải nén.";
        return false;
    }
    CreateDirectoryW(destDir.c_str(), nullptr);
    std::wstring command = L"\"" + tar + L"\" -x -f \"" + zipPath + L"\" -C \"" +
                           destDir + L"\"";

    STARTUPINFOW si = {};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi = {};
    if (!CreateProcessW(tar.c_str(), command.data(), nullptr, nullptr, FALSE,
                        CREATE_NO_WINDOW, nullptr, destDir.c_str(), &si, &pi)) {
        error = L"Không chạy được tar.exe để giải nén.";
        return false;
    }
    DWORD wait = WaitForSingleObject(pi.hProcess, 120000);
    DWORD exitCode = 1;
    if (wait == WAIT_OBJECT_0) GetExitCodeProcess(pi.hProcess, &exitCode);
    else TerminateProcess(pi.hProcess, 1);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    if (wait != WAIT_OBJECT_0 || exitCode != 0) {
        error = L"Giải nén tệp tải về không thành công.";
        return false;
    }
    return true;
}

// Find VietKi.exe inside an extracted archive. Archives usually wrap everything
// in one folder, so one level of nesting is searched as well.
bool findExeIn(const std::wstring& dir, int depth, std::wstring& found) {
    WIN32_FIND_DATAW fd = {};
    HANDLE h = FindFirstFileW((dir + L"\\*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return false;
    std::vector<std::wstring> subdirs;
    bool ok = false;
    do {
        std::wstring name = fd.cFileName;
        if (name == L"." || name == L"..") continue;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            subdirs.push_back(dir + L"\\" + name);
        } else if (_wcsicmp(name.c_str(), L"VietKi.exe") == 0) {
            found = dir + L"\\" + name;
            ok = true;
            break;
        }
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    if (ok || depth <= 0) return ok;
    for (const auto& sub : subdirs)
        if (findExeIn(sub, depth - 1, found)) return true;
    return false;
}

// --------------------------------------------------------------------------
// The swap
// --------------------------------------------------------------------------

bool applyUpdate(const std::wstring& newExe, std::wstring& error) {
    const std::wstring current = exePath();
    const std::wstring old = current + L".old";

    DeleteFileW(old.c_str());   // a leftover from an earlier update, if any
    // Windows refuses to overwrite a running .exe but allows renaming it, which
    // is the whole trick: after this the running image keeps executing from the
    // renamed file and the original path is free.
    if (!MoveFileExW(current.c_str(), old.c_str(), MOVEFILE_REPLACE_EXISTING)) {
        error = L"Không đổi tên được tệp chương trình hiện tại (lỗi " +
                std::to_wstring(GetLastError()) +
                L"). Có thể thư mục cài đặt không cho ghi.";
        return false;
    }
    if (!MoveFileExW(newExe.c_str(), current.c_str(),
                     MOVEFILE_REPLACE_EXISTING | MOVEFILE_COPY_ALLOWED)) {
        const DWORD code = GetLastError();
        MoveFileExW(old.c_str(), current.c_str(), MOVEFILE_REPLACE_EXISTING);
        error = L"Không đưa được bản mới vào chỗ cũ (lỗi " + std::to_wstring(code) +
                L"). Đã khôi phục bản đang dùng.";
        return false;
    }

    // The new instance waits for this process id to go away before it takes the
    // single-instance mutex; without that it would find the mutex held and exit.
    const std::wstring args = std::wstring(kUpdatedWaitArg) + L" " +
                              std::to_wstring(GetCurrentProcessId());
    const std::wstring dir = appDir();
    if ((INT_PTR)ShellExecuteW(nullptr, L"open", current.c_str(), args.c_str(),
                               dir.c_str(), SW_SHOWNORMAL) <= 32) {
        // The new build is already in place, so rolling back now would undo a
        // successful install. Ask for a manual start instead.
        error = L"Đã cài xong bản mới nhưng không khởi động lại được. "
                L"Hãy mở VietKi lại bằng tay.";
        return false;
    }
    return true;
}

// --------------------------------------------------------------------------
// Check worker
// --------------------------------------------------------------------------

struct CheckOutcome {
    bool ok = false;          // the request itself worked
    std::wstring error;
    bool hasUpdate = false;
    Release release;
    int assetIndex = -1;      // index into release.assets, or -1
};

std::atomic<bool> g_busy{false};

// --------------------------------------------------------------------------
// Update dialog
// --------------------------------------------------------------------------

struct Offer {
    Release release;
    int assetIndex = -1;
};

Offer g_offer;
std::thread g_worker;
std::atomic<bool> g_cancelDownload{false};

// Markdown release notes use bare \n; a Win32 multiline edit needs \r\n or it
// renders the whole body as one line.
std::wstring toEditText(const std::string& utf8) {
    std::wstring text = utf8ToWide(utf8);
    std::wstring out;
    out.reserve(text.size() + 16);
    for (size_t i = 0; i < text.size(); ++i) {
        if (text[i] == L'\n' && (i == 0 || text[i - 1] != L'\r')) out.push_back(L'\r');
        out.push_back(text[i]);
    }
    if (out.empty()) out = L"(Bản phát hành không kèm ghi chú.)";
    return out;
}

void setDownloadUi(HWND dlg, bool downloading) {
    EnableWindow(GetDlgItem(dlg, IDC_BTN_UPDATE_NOW), !downloading);
    EnableWindow(GetDlgItem(dlg, IDC_BTN_UPDATE_SKIP), !downloading);
    EnableWindow(GetDlgItem(dlg, IDCANCEL), !downloading);
    ShowWindow(GetDlgItem(dlg, IDC_UPDATE_PROGRESS), downloading ? SW_SHOW : SW_HIDE);
}

// Runs on the worker thread: download, verify, unpack. Posts WM_UPDATE_FINISHED
// with either the path of the .exe to install or an error message.
void downloadWorker(HWND dlg, Asset asset, Version offered) {
    std::wstring error;
    std::wstring resultPath;
    const std::wstring dir = updateDir();
    removeTree(dir);
    if (!CreateDirectoryW(dir.c_str(), nullptr) &&
        GetLastError() != ERROR_ALREADY_EXISTS) {
        error = L"Không tạo được thư mục tải tạm cạnh VietKi.exe.";
    }

    std::wstring downloaded;
    if (error.empty()) {
        downloaded = dir + L"\\" + utf8ToWide(asset.name);
        HANDLE file = CreateFileW(downloaded.c_str(), GENERIC_WRITE, 0, nullptr,
                                  CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file == INVALID_HANDLE_VALUE) {
            error = L"Không ghi được tệp tải về.";
        } else {
            long long lastPercent = -1;
            bool ok = httpGet(
                utf8ToWide(asset.url),
                [file](const void* data, DWORD len) {
                    if (g_cancelDownload.load()) return false;
                    DWORD written = 0;
                    return WriteFile(file, data, len, &written, nullptr) &&
                           written == len;
                },
                [dlg, &lastPercent](long long got, long long total) {
                    long long percent = total > 0 ? (got * 100 / total) : -1;
                    if (percent != lastPercent) {
                        lastPercent = percent;
                        PostMessageW(dlg, WM_UPDATE_PROGRESS, (WPARAM)percent, 0);
                    }
                },
                kMaxDownload, 60000, error);
            CloseHandle(file);
            if (!ok && error.empty()) error = L"Tải bản mới không thành công.";
        }
    }

    // GitHub publishes a digest for assets uploaded since 2025; older releases
    // have none, and an absent digest is not a failed check.
    if (error.empty() && asset.digest.rfind("sha256:", 0) == 0) {
        std::string actual;
        const std::string expected = asset.digest.substr(7);
        if (!sha256File(downloaded, actual)) {
            error = L"Không kiểm tra được mã băm của tệp tải về.";
        } else if (actual != expected) {
            error = L"Mã băm SHA-256 của tệp tải về không khớp với bản GitHub công "
                    L"bố. Đã huỷ cài đặt.";
        }
    }

    if (error.empty()) {
        const std::wstring name = utf8ToWide(asset.name);
        const bool isZip = name.size() > 4 &&
                           _wcsicmp(name.c_str() + name.size() - 4, L".zip") == 0;
        if (!isZip) {
            resultPath = downloaded;
        } else if (extractZip(downloaded, dir + L"\\unpacked", error)) {
            if (!findExeIn(dir + L"\\unpacked", 2, resultPath))
                error = L"Không tìm thấy VietKi.exe trong tệp tải về.";
        }
    }

    // Last gate before the swap: the file must actually be a newer VietKi. A
    // renamed or truncated download fails here rather than at the next launch,
    // when the old binary is already gone.
    if (error.empty()) {
        Version got;
        std::wstring product;
        if (!readFileIdentity(resultPath, got, product)) {
            error = L"Tệp tải về không phải là chương trình VietKi.";
        } else if (!product.empty() && _wcsicmp(product.c_str(), L"VietKi") != 0) {
            error = L"Tệp tải về thuộc chương trình khác (" + product + L").";
        } else if (vietki::update::compareVersions(got, runningVersion()) <= 0) {
            error = L"Tệp tải về không mới hơn bản đang chạy.";
        } else if (offered.valid &&
                   vietki::update::compareVersions(got, offered) != 0) {
            error = L"Phiên bản trong tệp tải về không khớp với bản đã công bố.";
        }
    }

    auto* payload = new std::wstring(error.empty() ? resultPath : error);
    PostMessageW(dlg, WM_UPDATE_FINISHED, error.empty() ? 1 : 0, (LPARAM)payload);
}

INT_PTR CALLBACK updateProc(HWND dlg, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_INITDIALOG: {
            const Release& r = g_offer.release;
            std::wstring head = L"Đã có VietKi " +
                                utf8ToWide(r.title.empty() ? r.tag : r.title) +
                                L".\r\nBạn đang dùng bản " + runningVersionString() +
                                L".";
            SetDlgItemTextW(dlg, IDC_UPDATE_HEADLINE, head.c_str());
            SetDlgItemTextW(dlg, IDC_UPDATE_NOTES, toEditText(r.notes).c_str());
            SendDlgItemMessageW(dlg, IDC_UPDATE_PROGRESS, PBM_SETRANGE32, 0, 100);
            ShowWindow(GetDlgItem(dlg, IDC_UPDATE_PROGRESS), SW_HIDE);

            if (g_offer.assetIndex < 0) {
                SetDlgItemTextW(dlg, IDC_BTN_UPDATE_NOW, L"Mở trang tải…");
                SetDlgItemTextW(dlg, IDC_UPDATE_STATUS,
                                L"Bản phát hành này không có tệp dành cho máy của "
                                L"bạn, hãy tải bằng tay.");
            } else if (!canSelfUpdate()) {
                SetDlgItemTextW(dlg, IDC_BTN_UPDATE_NOW, L"Mở trang tải…");
                SetDlgItemTextW(dlg, IDC_UPDATE_STATUS,
                                L"Thư mục cài đặt không cho ghi nên VietKi không tự "
                                L"cập nhật được.");
            }
            return TRUE;
        }
        case WM_UPDATE_PROGRESS: {
            const int percent = (int)(LONG_PTR)wParam;
            HWND bar = GetDlgItem(dlg, IDC_UPDATE_PROGRESS);
            if (percent < 0) {
                // No Content-Length: show motion rather than a fake percentage.
                SetWindowLongPtrW(bar, GWL_STYLE,
                                  GetWindowLongPtrW(bar, GWL_STYLE) | PBS_MARQUEE);
                SendMessageW(bar, PBM_SETMARQUEE, TRUE, 30);
            } else {
                SendMessageW(bar, PBM_SETPOS, (WPARAM)percent, 0);
                SetDlgItemTextW(dlg, IDC_UPDATE_STATUS,
                                (L"Đang tải… " + std::to_wstring(percent) + L"%").c_str());
            }
            return TRUE;
        }
        case WM_UPDATE_FINISHED: {
            std::unique_ptr<std::wstring> payload((std::wstring*)lParam);
            if (g_worker.joinable()) g_worker.join();
            setDownloadUi(dlg, false);
            if (!wParam) {
                SetDlgItemTextW(dlg, IDC_UPDATE_STATUS, payload->c_str());
                MessageBoxW(dlg, payload->c_str(), L"VietKi — Cập nhật",
                            MB_ICONERROR | MB_OK);
                return TRUE;
            }
            SetDlgItemTextW(dlg, IDC_UPDATE_STATUS, L"Đang cài đặt…");
            std::wstring error;
            if (!applyUpdate(*payload, error)) {
                MessageBoxW(dlg, error.c_str(), L"VietKi — Cập nhật",
                            MB_ICONERROR | MB_OK);
                SetDlgItemTextW(dlg, IDC_UPDATE_STATUS, error.c_str());
                return TRUE;
            }
            // The replacement is running; this process closes so it can take the
            // hook and the tray icon.
            EndDialog(dlg, IDOK);
            PostMessageW(state().messageWindow, WM_CLOSE, 0, 0);
            return TRUE;
        }
        case WM_COMMAND:
            switch (LOWORD(wParam)) {
                case IDC_BTN_UPDATE_NOW: {
                    const bool canInstall = g_offer.assetIndex >= 0 && canSelfUpdate();
                    if (!canInstall) {
                        const std::string url = g_offer.release.pageUrl.empty()
                                                    ? vietki::update::releasesPageUrl()
                                                    : g_offer.release.pageUrl;
                        ShellExecuteW(nullptr, L"open", utf8ToWide(url).c_str(),
                                      nullptr, nullptr, SW_SHOWNORMAL);
                        EndDialog(dlg, IDCANCEL);
                        return TRUE;
                    }
                    g_cancelDownload = false;
                    setDownloadUi(dlg, true);
                    SetDlgItemTextW(dlg, IDC_UPDATE_STATUS, L"Đang tải…");
                    const Asset asset = g_offer.release.assets[(size_t)g_offer.assetIndex];
                    const Version offered = g_offer.release.version;
                    g_worker = std::thread(downloadWorker, dlg, asset, offered);
                    return TRUE;
                }
                case IDC_BTN_UPDATE_SKIP: {
                    AppConfig& cfg = state().config;
                    cfg.updateSkipVersion = utf8ToWide(g_offer.release.tag);
                    saveConfig(cfg);
                    EndDialog(dlg, IDCANCEL);
                    return TRUE;
                }
                case IDCANCEL:
                    EndDialog(dlg, IDCANCEL);
                    return TRUE;
                default:
                    break;
            }
            return FALSE;
        case WM_CLOSE:
            // Ignored while a download is running: the worker thread holds this
            // HWND to post to, so the dialog must outlive it.
            if (!IsWindowEnabled(GetDlgItem(dlg, IDCANCEL))) return TRUE;
            EndDialog(dlg, IDCANCEL);
            return TRUE;
        default:
            break;
    }
    return FALSE;
}

void showUpdateDialog(const Release& release, int assetIndex) {
    g_offer.release = release;
    g_offer.assetIndex = assetIndex;
    DialogBoxParamW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(IDD_UPDATE),
                    state().messageWindow, updateProc, 0);
    g_offer = Offer{};
}

} // namespace

// --------------------------------------------------------------------------

Version runningVersion() {
    // Cached: this is read on every HTTP request (it goes into the User-Agent)
    // and it cannot change while the process runs.
    static Version cached = [] {
        Version v;
        std::wstring product;
        if (!readFileIdentity(exePath(), v, product)) v = Version{};
        return v;
    }();
    return cached;
}

std::wstring runningVersionString() {
    const Version v = runningVersion();
    if (!v.valid) return L"0.0.0";
    return std::to_wstring(v.major) + L"." + std::to_wstring(v.minor) + L"." +
           std::to_wstring(v.patch);
}

vietki::update::Target updateTarget() {
    vietki::update::Target t;
    t.os = vietki::update::Os::Windows;
    t.arch = vietki::update::Arch::X64;
    // An x64 build runs on an ARM machine through emulation, so ask the OS for
    // the *machine's* architecture rather than assuming our own: that way an ARM
    // laptop is offered the native ARM build once one is published.
    USHORT processMachine = 0, nativeMachine = 0;
    auto isWow64Process2 = reinterpret_cast<BOOL(WINAPI*)(HANDLE, USHORT*, USHORT*)>(
        GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "IsWow64Process2"));
    if (isWow64Process2 &&
        isWow64Process2(GetCurrentProcess(), &processMachine, &nativeMachine)) {
        if (nativeMachine == IMAGE_FILE_MACHINE_ARM64)
            t.arch = vietki::update::Arch::Arm64;
    }
    return t;
}

bool canSelfUpdate() {
    // The only reliable test is to try: ACLs, read-only attributes and
    // virtualisation all conspire to make anything else a guess.
    const std::wstring probe = appDir() + L"\\.vietki-write-test";
    HANDLE h = CreateFileW(probe.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                           FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE,
                           nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    CloseHandle(h);
    return true;
}

void cleanupAfterUpdate() {
    // Reaching this means the new build started, so the copy of the old one it
    // renamed aside has done its job.
    DeleteFileW((exePath() + L".old").c_str());
    removeTree(updateDir());
}

bool updateCheckInProgress() { return g_busy.load(); }

void startUpdateCheck(bool userInitiated) {
    bool expected = false;
    if (!g_busy.compare_exchange_strong(expected, true)) return;

    HWND target = state().messageWindow;
    // Read the config on this thread; the worker must not touch AppConfig, which
    // the message thread owns and rewrites on every settings change.
    const std::string skipped = wideToUtf8(state().config.updateSkipVersion);
    std::thread([target, userInitiated, skipped] {
        auto* outcome = new CheckOutcome();
        std::string body;
        if (!httpGetString(utf8ToWide(vietki::update::latestReleaseUrl()), body,
                           outcome->error)) {
            PostMessageW(target, WM_VIETKI_UPDATE_DONE, (WPARAM)userInitiated,
                         (LPARAM)outcome);
            return;
        }
        outcome->ok = true;
        outcome->release = vietki::update::parseReleaseJson(body);
        if (!outcome->release.valid) {
            outcome->ok = false;
            outcome->error = L"Không đọc được thông tin bản phát hành từ GitHub.";
        } else if (vietki::update::shouldOffer(outcome->release, runningVersion(),
                                               skipped)) {
            outcome->hasUpdate = true;
            outcome->assetIndex = vietki::update::pickAsset(outcome->release,
                                                            updateTarget());
        }
        PostMessageW(target, WM_VIETKI_UPDATE_DONE, (WPARAM)userInitiated,
                     (LPARAM)outcome);
    }).detach();
}

void onUpdateCheckDone(WPARAM userInitiated, LPARAM result) {
    std::unique_ptr<CheckOutcome> outcome((CheckOutcome*)result);
    g_busy = false;
    const bool manual = userInitiated != 0;

    AppConfig& cfg = state().config;
    if (outcome->ok) {
        // Only a check that actually reached GitHub resets the clock; a failed
        // one must not buy another 24 hours of silence.
        cfg.updateLastCheck = (long long)time(nullptr);
        saveConfig(cfg);
    }
    refreshSettingsWindow();

    if (!outcome->ok) {
        if (manual)
            MessageBoxW(state().settingsWindow ? state().settingsWindow
                                               : state().messageWindow,
                        outcome->error.c_str(), L"VietKi — Cập nhật",
                        MB_ICONWARNING | MB_OK);
        return;
    }
    if (!outcome->hasUpdate) {
        if (manual)
            MessageBoxW(state().settingsWindow ? state().settingsWindow
                                               : state().messageWindow,
                        (L"Bạn đang dùng bản mới nhất (" + runningVersionString() +
                         L").")
                            .c_str(),
                        L"VietKi — Cập nhật", MB_ICONINFORMATION | MB_OK);
        return;
    }
    showUpdateDialog(outcome->release, outcome->assetIndex);
}

} // namespace vietki::win
