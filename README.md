<div align="center">
  <img src="assets/VietKi.png" alt="VietKi" width="112">

  # VietKi

  **Bộ gõ tiếng Việt nhỏ gọn, đa nền tảng, viết bằng C++17.**

  Telex · VNI · Unicode dựng sẵn · Windows · macOS · Linux (IBus)

  [![License: GPL v3](https://img.shields.io/badge/License-GPLv3-blue.svg)](LICENSE)
  ![C++17](https://img.shields.io/badge/C%2B%2B-17-00599C.svg)
  ![Platforms](https://img.shields.io/badge/platform-Windows%20%7C%20macOS%20%7C%20Linux-lightgrey.svg)

  [Tính năng](#-tính-năng) · [Cài đặt](#-cài-đặt--biên-dịch) · [Kiến trúc](#-kiến-trúc) · [Ủng hộ](#-ủng-hộ) · [Ghi nhận](#-ghi-nhận)
</div>

---

VietKi là một bộ gõ tiếng Việt cá nhân. Một engine C++ dùng chung xử lý tiếng
Việt, còn mỗi hệ điều hành có một lớp tích hợp mỏng riêng: Windows/macOS dùng
**keyboard hook + key injection**, còn Linux dùng **engine IBus** (mô hình
composition/preedit) để chạy được cả trên X11 lẫn Wayland.

> [!IMPORTANT]
> Dự án đang trong giai đoạn phát triển. Windows là nền tảng chính; macOS và
> Linux có shell riêng nhưng có thể còn khác biệt về trải nghiệm.

## ✨ Tính năng

- Gõ tiếng Việt bằng **Telex** và **VNI**.
- Xuất **Unicode dựng sẵn (NFC)**.
- Đặt dấu kiểu mới hoặc kiểu cũ.
- Kiểm tra cấu trúc âm tiết và tự khôi phục từ không hợp lệ.
- **Gõ tắt**: `vk` + dấu cách → `vũ khí`. Bảng do bạn tự khai, mặc định trống.
- Bật/tắt nhanh bằng `Ctrl+Shift` mặc định; hotkey có thể tùy chỉnh.
- Cho phép loại trừ app, đảo tạm V-/V+ cho app hiện tại và tự khôi phục khi
  rời app nếu bật tùy chọn.
- Cửa sổ cài đặt trên Windows với các nhóm Cơ bản, Phím tắt, Hệ thống, Chơi
  game, Gõ tắt và Thống kê.
- Chế độ Game: danh sách game riêng, hai kiểu dùng là đảo V-/V+ cho game hiện
  tại hoặc bật phiên gõ tiếng Việt tạm thời bằng phím trigger; có overlay và
  tùy chọn dán Unicode cho game khó nhận ký tự.
- Tùy chọn sửa lỗi dấu trong app có autocomplete bằng cách thay thế vùng chọn.
- Khởi động cùng hệ thống; trên Windows có thêm tùy chọn chạy elevated khi đăng
  nhập để gõ được trong cửa sổ admin.
- Chạy portable, không cần installer.
- Thống kê gõ phím và **bản đồ nhiệt bàn phím** (Windows, macOS), đều mặc định
  tắt, có công tắc riêng và lưu ở hai tệp riêng nên xoá bên nào cũng không ảnh
  hưởng bên kia.
- Không ghi log, lưu trữ hay gửi nội dung phím gõ đi đâu. Bộ đệm của âm tiết
  hiện tại chỉ tồn tại trong RAM và được xóa khi kết thúc từ. Hai tính năng
  thống kê ở trên là tuỳ chọn, chỉ ghi cục bộ, và xoá được bất cứ lúc nào.

## Microsoft Teams và các ứng dụng web trên Windows

VietKi mặc định áp dụng chế độ dán chữ có dấu cho Teams mới (`ms-teams.exe`), Outlook mới và WhatsApp. Nếu cấu hình cũ đã có mục `[UngDungDanClipboard]`, danh sách trong mục đó thay thế mặc định; hãy thêm tên còn thiếu vào mục hiện có. Xem [cấu hình mẫu](examples/windows-paste-compat.ini), lưu `config.ini` cạnh `VietKi.exe` rồi khởi động lại VietKi. Đây là cấu hình Windows cho ứng dụng desktop; Teams trong trình duyệt dùng tên tiến trình của trình duyệt.

Chế độ này dùng clipboard tạm thời để dán chữ có dấu; nội dung clipboard không phải văn bản (như ảnh hoặc tệp) có thể không được khôi phục. Tên tiến trình có thể khác tùy phiên bản ứng dụng.

## Ghi chú phát hành

Xem [ghi chú 0.6.3](RELEASE_NOTES_0.6.3.md) và [changelog](CHANGELOG.md). GitHub Actions build và kiểm thử Windows/macOS, xuất artifact để tải từ từng lượt chạy. Bản macOS trong CI chỉ ký ad hoc, chưa notarize; cần ký Developer ID và notarize trước khi phân phối rộng rãi.

## ⌨️ Gõ tắt

Gõ một khoá ngắn rồi kết thúc từ, VietKi thay bằng nội dung dài:

```text
vk␣   →  vũ khí␣
ntn,  →  như thế nào,
```

- Bung khi **kết thúc từ**: dấu cách, dấu câu, Tab hoặc Enter. Gõ `vk` ở giữa một
  từ dài hơn (`vkontakte`) thì không bung. Phím mũi tên, Home/End hay Esc chỉ
  kết thúc phần đang gõ, không bung.
- Bấm **Backspace ngay sau khi bung** để lấy lại khoá cũ (`vũ khí␣` → `vk`), rồi
  gõ tiếp bình thường.
- Khoá **không phân biệt hoa/thường**, nhưng cách bạn gõ khoá quyết định chữ hoa
  của kết quả: `vk` → `vũ khí`, `Vk` → `Vũ khí`, `VK` → `VŨ KHÍ`.
- Khoá viết theo chữ nhìn thấy hay theo phím thô đều được: `đc=được` và
  `ddc=được` cùng chạy.
- **Không** bung trong app đang ở chế độ tiếng Anh (V-) và trong app thuộc danh
  sách Chơi game.

Bảng nằm trong tệp `macro.txt` (UTF-8), mặc định **trống** — VietKi không tự ý
thay chữ nào cho tới khi bạn khai:

| Nền tảng | Đường dẫn |
| --- | --- |
| Windows | cạnh `VietKi.exe`, cùng chỗ với `config.ini` |
| macOS | cạnh `config.ini` trong Application Support |
| Linux | `~/.config/vietki/macro.txt` |

```text
# macro.txt
vk=vũ khí
đc=được
ntn=như thế nào
```

Windows và macOS đều có tab **Gõ tắt** trong cửa sổ cài đặt để thêm/sửa/xoá;
Windows thêm nhập/xuất tệp, macOS thêm nút mở thẳng `macro.txt` bằng trình soạn
thảo. Trên Linux thì sửa tệp bằng tay — không cần `ibus restart`, VietKi tự đọc
lại khi bạn chuyển sang app khác. Tắt hẳn tính năng bằng khoá
`macro_enabled=false` trong `config.ini`.

## 📦 Cài đặt & biên dịch

Yêu cầu chung:

- CMake 3.20 trở lên.
- Trình biên dịch hỗ trợ C++17.

### Windows

Yêu cầu Visual Studio 2022 Build Tools với MSVC và Windows SDK. Chạy trong
**Developer PowerShell** hoặc **Developer Command Prompt for VS 2022**:

```powershell
.\build-windows.ps1
```

File chạy được tạo tại `build/Release/VietKi.exe`.

Bạn cũng có thể dùng `build-windows.cmd` trong Developer Command Prompt, hoặc
`sh build-windows.sh` từ Git Bash có sẵn môi trường MSVC.

VietKi lưu cấu hình trong `config.ini` cạnh `VietKi.exe`. Lần chạy thủ công sẽ
mở cửa sổ cài đặt; lần chạy cùng Windows dùng tham số `--autostart` và nằm yên
trong tray. Nếu cần gõ vào app đang chạy quyền admin, hãy chọn **Chạy với quyền
Admin** hoặc bật autostart elevated trong cài đặt.

### macOS

Yêu cầu Xcode Command Line Tools và CMake. Cách nhanh nhất:

```sh
./build-mac.sh
open build-mac/VietKi.app
```

Hoặc build thủ công:

```sh
cmake -B build-mac -S . -DVIETKI_MACOS=ON
cmake --build build-mac
codesign --force --deep --sign - build-mac/VietKi.app
```

Sau khi chạy lần đầu, hãy cấp quyền **Accessibility** và **Input Monitoring**
cho VietKi trong *System Settings → Privacy & Security*.

Icon `.icns` đã được commit tại `assets/VietKi.icns`. Chỉ cần tạo lại iconset
khi thay nguồn ảnh trong `assets/`.

### Ubuntu / Linux (IBus)

Trên Linux, VietKi là một **engine IBus** (mô hình composition/preedit) thay vì
hook toàn cục — đây là cách duy nhất hoạt động được trên **cả X11 lẫn Wayland**,
vì Wayland không cho một tiến trình chặn/bơm phím của tiến trình khác. Chi tiết


Script sau cài các gói phát triển cần thiết bằng `apt` rồi biên dịch engine:

```sh
sh build-ubuntu.sh
```

Script tạo binary `build-linux/ibus-engine-vietki` và gói Debian
`build-linux/ibus-vietki_<version>_<arch>.deb`:

```sh
sudo apt install ./build-linux/ibus-vietki_<version>_<arch>.deb
ibus restart          # hoặc logout/login
```

Sau khi cài, mở **Settings → Keyboard → Input Sources**, thêm **VietKi**, rồi
chuyển Việt/Anh bằng phím tắt hệ thống (mặc định **Super+Space**). Kiểu gõ
(Telex/VNI) và bật/tắt tiếng Việt có thể đổi nhanh trong menu của IBus ở panel.

Cấu hình Linux nằm tại `~/.config/vietki/config.ini`, mục `[General]`, gồm
`method`, `tone`, `spellCheck`, `enabled`, `lockWordAfterCancel`,
`restoreAfterSpace` và `fixWholeWord`. File tự mô tả từng khoá ở phần đầu, và
được ghi lại toàn bộ mỗi khi bạn đổi cài đặt từ menu panel IBus — nên các mục
dành cho bản Windows/macOS (`[AppLoaiTru]`, `[UngDungGame]`...) sẽ bị bỏ.

Riêng `restoreAfterSpace` (bấm Backspace ngay sau Space để khôi phục từ vừa
chốt) **chưa có hiệu lực trên Linux**: nó sửa phần chữ đã nằm trong ứng dụng,
việc mà mô hình preedit chỉ làm được qua surrounding text và không phải app IBus
nào cũng hỗ trợ. Khoá vẫn được đọc và giữ nguyên trong file.

Các tính năng loại-trừ-theo-app, đảo V-/V+ và phím tắt override của bản
Windows/macOS **không áp dụng** trên Linux. Nếu
app Qt/Electron/Java không nhận tiếng Việt, đặt các biến môi trường
`GTK_IM_MODULE=ibus`, `QT_IM_MODULE=ibus`, `XMODIFIERS=@im=ibus`.

### Chạy unit test

```sh
cmake -B build -S .
cmake --build build --target vietki_tests
ctest --test-dir build --output-on-failure
```

## 🧩 Kiến trúc

```text
core/       Engine C++17 độc lập hệ điều hành
windows/    Win32 low-level hook, SendInput/clipboard injection, tray, settings
macos/      CGEventTap, CGEvent/clipboard injection và status bar
linux/      IBus engine (composition/preedit) bọc core, chạy X11 + Wayland
tests/      Unit test cho engine và state machine Gaming Mode
assets/     Icon và tài nguyên giao diện
```

Engine giữ các phím thô của âm tiết hiện tại, dựng lại toàn bộ kết quả sau mỗi
phím rồi tính phần khác biệt cần xóa và chèn. Cách làm này giúp vị trí dấu không
phụ thuộc vào thời điểm người dùng gõ phím dấu.

Các shell hệ điều hành chỉ làm phần tích hợp: bắt phím, xác định app đang focus,
áp dụng danh sách loại trừ/game, rồi thực thi kết quả engine bằng injection phù
hợp với nền tảng. Cấu hình được lưu cục bộ và có thể chỉnh tay.


## ☕ Ủng hộ

VietKi miễn phí và mã nguồn mở. Nếu dự án giúp bạn gõ tiếng Việt vui vẻ hơn, bạn
có thể [mời tác giả một ly cà phê](https://github.com/sponsors/linhnh285) để
tiếp thêm nhiên liệu cho những buổi săn bug dấu má :D. Hoặc mã QR momo: 

![Mã QR momo](/assets/momo.jpg)

## 🙏 Ghi nhận

VietKi có tham khảo các ý tưởng, hành vi bộ gõ và kinh nghiệm triển khai từ:

- [UniKey](https://www.unikey.org/) của Phạm Kim Long — đặc biệt là cách tiếp
  cận kiểm tra âm tiết tiếng Việt mà không cần từ điển từ.
- [OpenKey](https://github.com/tuyenvm/OpenKey) của Mai Vũ Tuyên — đặc biệt là
  mô hình sửa chuỗi bằng Backspace/key injection và các tùy chọn trải nghiệm.

UniKey và OpenKey là các dự án độc lập, được phân phối theo giấy phép riêng của
chúng. Việc nhắc đến hai dự án nhằm ghi nhận nguồn tham khảo, không ngụ ý các
tác giả đó bảo trợ hoặc chứng nhận VietKi.

Unit test sử dụng single-header
[doctest](https://github.com/doctest/doctest), được phân phối theo MIT License.
Chi tiết xem tại [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

## 📄 Giấy phép

Mã nguồn VietKi được phát hành theo
[GNU General Public License v3.0](LICENSE). Bạn được tự do sử dụng, nghiên cứu,
chỉnh sửa và phân phối lại; các phiên bản phân phối lại hoặc phát triển từ VietKi
cũng phải giữ mã nguồn mở theo GPL-3.0.

Copyright © 2026 LinhNH.
