# Changelog

Các thay đổi đáng chú ý của VietKi. Định dạng theo
[Keep a Changelog](https://keepachangelog.com/vi/1.1.0/), phiên bản theo
[SemVer](https://semver.org/lang/vi/).

> Số phiên bản được khai ở `project(VietKi VERSION ...)` trong `CMakeLists.txt`,
> và còn năm bản sao khác do các công cụ ngoài CMake đọc. Danh sách đầy đủ nằm
> ngay trên dòng `project()` — bump thì bump cả năm.

## [0.6.3] — 2026-09-17

### Thêm

- **Kiểm tra và cài bản mới** (Windows và macOS). Đọc release mới nhất trên
  GitHub, so với phiên bản đang chạy, và chỉ tải khi bạn bấm nút — không có gì
  được cài âm thầm. Tắt bằng `update_check=false`.
  - Bỏ qua bản nháp và bản thử nghiệm; có nút bỏ qua hẳn một phiên bản
    (`update_skip_version`).
  - Chọn đúng tệp cho máy theo tên asset, rộng rãi về cách đặt tên
    (`win`/`windows`, `x64`/`x86_64`/`amd64`, `arm64`/`aarch64`) nhưng nghiêm về
    phần mở rộng, nên `.dmg` không bao giờ bị đưa cho Windows. Máy ARM chạy bản
    x64 vẫn được mời bản ARM vì kiến trúc lấy theo CPU thật, không theo bản build.
  - Đối chiếu SHA-256 khi GitHub có công bố digest cho asset đó.
  - Windows đổi tên chính mình rồi dời bản mới vào chỗ cũ và khởi động lại —
    không ghi file `.bat`/`.ps1` ra đĩa, vì thứ đó trông y hệt malware dưới mắt
    mọi phần mềm diệt virus.
  - Phiên bản đang chạy được đọc ngược từ `VS_VERSION_INFO` của chính binary, nên
    trình cập nhật không nằm trong danh sách "bump số ở năm chỗ".
  - Phần quyết định (bản này có mới hơn không, tệp nào là của máy này) nằm ở
    `core/src/update.cpp` dùng chung nên có unit test, chỉ phần tải/ghi/hoán đổi
    là riêng theo nền tảng.

### Sửa

- **Gõ được `Đ` trong từ viết tắt** (mọi nền tảng). `MDD` ra `MDD` chứ không ra
  `MĐ`, và cả `HĐND`, `TĐ`, `CĐ`, `đc`, `đk` đều không gõ nổi khi bật kiểm tra
  chính tả. Nguyên nhân: `md` không phải tiền tố của phụ âm đầu hợp lệ nào, nên
  từ bị khoá thành chữ thô ngay ở phím thứ **hai** — phím `d` thứ ba không còn
  cơ hội tạo `đ`.
  - Kiểm tra chính tả không còn phán xét buffer **chưa có nguyên âm**. An toàn vì
    `dd→đ` là biến đổi duy nhất có thể kích hoạt khi chưa có nguyên âm (phím
    thanh điệu cần `hasVowel()`, còn `w` thì tự sinh nguyên âm). Từ nước ngoài
    vẫn bị bắt ngay khi nguyên âm đầu tiên xuất hiện: `address`, `odd`, `hidden`,
    `string`, `pdf`, `html`, `tphcm` giữ nguyên.
  - Muốn `dd` theo nghĩa đen thì dùng lối thoát Telex quen thuộc — gõ phím lần
    thứ ba: `mddd` → `mdd`.
- **Thanh địa chỉ Chrome/Edge: `oo` ra `oô`, `ddaay` ra `dđây`** (Windows).
  Chrome nhét gợi ý tự bồi *vào trong ô* dưới dạng text đang bôi đen ngay sau con
  trỏ, nên Backspace xoá gợi ý thay vì xoá chữ. Nay VietKi bấm `Delete` dẹp gợi ý
  trước rồi mới Backspace (`InjectMode::DismissAutocomplete`). Đo được: `Delete`
  là no-op khi không có gợi ý, nên không ăn mất chữ nào.
- **"Sửa lỗi dấu gợi ý" bật lên còn hỏng nặng hơn** (Windows). Shift+Trái được
  gửi bằng `VK_SHIFT` trần, không scan code, và `VK_LEFT` thiếu cờ
  `KEYEVENTF_EXTENDEDKEY` (thành scan code `0x4B` = Numpad4). Trên build đo được,
  Chrome chỉ thấy phím Trái trơn nên **không bôi đen được gì**, và chữ thay thế bị
  chèn vào giữa từ: `oôutlook.office.com/mail/`. Nay dùng `VK_LSHIFT` + scan code
  thật + cờ extended. (Phép đo này lấy bằng harness, độc lập với `config.ini`;
  nhưng lỗi `oô` mà người dùng gặp lại **không** đi qua đường này — xem §5.1
  trong `docs/WINDOWS_INPUT_QUIRKS.md`.)
- **Mục `[Autocomplete]` rỗng làm tính năng chết âm thầm** (Windows). File
  `config.ini` có sẵn mục này nhưng không có dòng nào thì danh sách app rỗng,
  `useAutocompleteFix` luôn false dù ô "Sửa lỗi dấu gợi ý" hiển thị đã bật — và
  lúc lưu lại ghi y nguyên mục rỗng đó nên không bao giờ tự hồi phục. Đường xử lý
  thanh địa chỉ nay không phụ thuộc danh sách nữa: UIA đã xác nhận control **chính
  là** omnibox thì thêm một phép kiểm tra danh sách sửa tay chỉ tạo thêm đúng một
  cách để tính năng chết. Danh sách vẫn giữ nghĩa cho Notepad/Firefox, nơi không
  nhận diện được control.

### Tài liệu

- Thêm `docs/WINDOWS_INPUT_QUIRKS.md`: số liệu đo thực tế của từng cách inject
  trên từng loại ô nhập, kèm build Windows/Chrome đã đo, lý do mỗi lựa chọn, cách
  dựng lại phép đo, và phần nào **chưa** được kiểm chứng. Các hình dạng
  `SendInput` trong `injector.cpp` trông thừa thãi nhưng không thừa — mỗi cái đều
  thay cho một dạng "gọn hơn" đã từng ship và hỏng âm thầm.
- `docs/WINDOWS_INPUT_QUIRKS.md` §5, §6 và mục **Recheck**: máy Windows 11 26H2
  build `26340.9482` + Chrome `152.0.7977.84` gõ đúng ngay từ 0.6.2, và 0.6.3
  cũng không hồi quy ở đó. Nhưng máy đó có `chrome.exe` trong `[Autocomplete]`
  còn máy báo lỗi thì mục này rỗng, nên **hai máy chưa bao giờ chạy cùng một
  nhánh code** ở 0.6.2: chỉ riêng khác biệt cấu hình đã đủ giải thích triệu chứng
  `oô`, và chưa có bằng chứng nào cho giả thuyết "khác phiên bản Windows/Chrome".
  Nhưng máy đó mang **hai lỗi độc lập chồng lên nhau** — sửa cấu hình chỉ đổi
  `oô` thành `oôutlook.office.com/mail/`, vì chord Shift+Trái trần của `de016ab`
  đã được đo là không bôi đen được gì ở đó. Tức là phần sửa logic trong `2cab0e1`
  **không** phải chỉ để bù cho cấu hình thiếu. Đã ghi lại việc cần kiểm chứng
  lại, và cả việc công tắc `autocompleteFix` hiện vẫn chặn cả đường thanh địa chỉ
  (tắt đi là `oô` quay lại).

## [0.6.2] — 2026-08-14

### Thêm

- **Gõ tắt.** Gõ một khoá ngắn rồi kết thúc từ, VietKi thay bằng nội dung dài
  (`vk` + dấu cách → `vũ khí`). Bung khi kết thúc từ: dấu cách, dấu câu, Tab hoặc
  Enter. Bấm **Backspace ngay sau đó** để hoàn tác về khoá cũ.
  - Khoá không phân biệt hoa/thường, nhưng cách gõ khoá quyết định chữ hoa của
    kết quả: `vk` → `vũ khí`, `Vk` → `Vũ khí`, `VK` → `VŨ KHÍ`.
  - Khoá viết theo chữ nhìn thấy hay theo phím thô đều chạy: `đc=được` và
    `ddc=được` là như nhau.
  - Bảng nằm trong `macro.txt` (UTF-8) cạnh `config.ini`, **mặc định trống** nên
    không có gì bị thay khi bạn chưa khai. Tắt hẳn bằng `macro_enabled=false`.
  - Không bung trong app đang ở chế độ tiếng Anh (V-) và trong app thuộc danh
    sách Chơi game.
  - Windows và macOS có tab **Gõ tắt** trong cài đặt. Windows: thêm/sửa/xoá và
    nhập/xuất tệp, áp dụng khi bấm Lưu. macOS: thêm/sửa/xoá áp dụng ngay (đúng
    nếp của cửa sổ cài đặt macOS, vốn không có nút Lưu), kèm nút mở `macro.txt`
    và nút nạp lại. Linux hiện sửa tệp bằng tay, cần `ibus restart`.
- **Bản đồ nhiệt bàn phím** (Windows và macOS). Đếm số lần bấm từng phím rồi vẽ
  thành bàn phím tô màu theo tần suất — xanh lá nhạt tới xanh lá đậm, thang màu
  logarit để phím ít dùng vẫn phân biệt được. Mặc định **tắt**.
  - Windows: cửa sổ riêng, mở bằng nút **Xem bản đồ nhiệt…** ở tab Thống kê.
  - macOS: tab **Bản đồ nhiệt** trong cửa sổ cài đặt.
  - Linux **không có**: tính năng này thuộc về nơi có giao diện cài đặt, mà engine
    IBus thì không có. Bản dữ liệu ở đó cũng sẽ mang nghĩa hẹp hơn, vì engine chỉ
    thấy phím gõ khi nguồn nhập VietKi đang được chọn.
  - Hai nền tảng không dùng chung tệp được: Windows đếm theo virtual-key, macOS
    theo keycode `kVK_*`. Tệp có dòng `keymap=` nên không bao giờ đọc nhầm loại.
  - Phần format tệp, thang logarit và dải màu nằm ở `core/src/keycount.cpp` dùng
    chung — nhờ đó phần tính toán của bản macOS vẫn có unit test, dù shell macOS
    không compile được trên máy phát triển Windows.
  - Dữ liệu lưu riêng ở `heatmap.dat`, **tách khỏi** `typing_stats.dat`, và có
    công tắc riêng — bật cái này không kéo theo cái kia, xoá bên nào cũng không
    ảnh hưởng bên kia.
  - Chỉ lưu con số mỗi phím, không lưu thứ tự bấm nên không dựng lại được nội
    dung đã gõ. Không đếm Shift/Ctrl/Alt và không đếm phím tắt.
  - **Chỉ đếm phím bạn tự bấm.** Backspace và chữ mới do VietKi tự gửi khi thay
    chữ tiếng Việt không bao giờ được tính: chỗ đếm nằm sau cửa kiểm sự kiện tự
    sinh (`LLKHF_INJECTED` trên Windows, `kInjectMagic` trên macOS) nên các sự
    kiện đó đã bị bỏ trước khi tới.
  - **Giữ phím cho nó tự lặp chỉ tính một lần bấm.** Trước đây mỗi nhịp tự lặp là
    một lần đếm, nên chỉ cần giữ Backspace để xoá một từ là Backspace nhảy lên
    thành phím nhiều nhất — trông y như thể bản đồ nhiệt đang đếm cả Backspace do
    VietKi gửi. Windows theo dõi trạng thái phím đang giữ (hook cấp thấp không có
    cờ tự lặp), macOS dùng `kCGKeyboardEventAutorepeat`.
  - Mở bằng nút **Xem bản đồ nhiệt…** ở tab Thống kê.
- `Engine::onBackspacePreedit()` cho các shell dùng mô hình composition
  (IBus hôm nay, TSF/IMKit sau này).

### Sửa

- **Linux: bật/tắt từ menu panel IBus làm mất cấu hình.** `saveCoreConfig()` chỉ
  ghi 4 trong 7 khoá, nên `lockWordAfterCancel` và `restoreAfterSpace` bị xoá mỗi
  lần đổi Telex/VNI hay bật/tắt tiếng Việt; `fixWholeWord` thì chưa từng được
  đọc. Nay ghi đủ cả 7, và ghi qua tệp tạm rồi `rename()` để crash giữa lúc ghi
  không để lại tệp rỗng.
- **Linux: Backspace lùi theo phím thô thay vì theo chữ trên màn hình.** Gõ `air`
  ra `ải`, bấm Backspace trước đây thành `ai`; nay thành `ả` và vẫn tiếp tục
  compose, giống Windows/macOS. Dùng API mới `onBackspacePreedit()` — hàm
  `onBackspace()` của mô hình hook có hai nhánh giao việc xoá cho ứng dụng, mà ở
  mô hình preedit thì làm thế sẽ ăn mất chữ đã commit.
- **Cả ba shell: phím mũi tên không còn được coi là kết thúc từ.** Mũi tên,
  Home/End, PageUp/Down, Esc, Delete và Insert vẫn kết thúc phần đang gõ nhưng
  không kích hoạt gõ tắt — viết lại chữ ngay dưới lúc con trỏ đang di chuyển là
  hành vi không ai muốn.
- **macOS: `fixWholeWord` chưa bao giờ được đọc từ cấu hình.** Bốn chỗ khởi tạo
  `Config` dùng positional aggregate init, nên field thêm sau cùng bị âm thầm về
  mặc định. Cả bốn đã chuyển sang gán theo tên.
- Thống kê gõ phím đếm đúng nội dung đã bung thay vì khoá viết tắt.
- **Linux: `macroEnabled` cũng chưa được đọc hay ghi** — đúng cùng một lớp lỗi
  với `fixWholeWord`, nên không có cách nào tắt gõ tắt từ `config.ini`. Nay đã
  đọc/ghi, và có thêm một test khẳng định mọi khoá đọc được đều được ghi lại, để
  lớp lỗi này không tái diễn.
- **Linux: sửa `macro.txt` không còn cần `ibus restart`.** VietKi kiểm tra lại
  dấu thời gian của tệp mỗi lần bạn chuyển app, nên thay đổi có hiệu lực ngay ở
  app kế tiếp.

### Thay đổi

- `docs/README.md` phần Linux viết lại: bản mô tả cũ vẫn nói về kiến trúc
  XRecord/XTest + AppIndicator không còn tồn tại trong mã nguồn.
- README bổ sung mục Gõ tắt và bảng khoá `[General]` đầy đủ cho Linux.
- Tách định dạng `config.ini` của Linux ra `linux/src/config_ini.{h,cpp}`, không
  phụ thuộc IBus/GLib nên test được trên mọi nền tảng.
- `ibus-engine-vietki --help` liệt kê các tuỳ chọn dòng lệnh.
- Unit test: 53 → 143 (thêm 90), chạy trên cả MSVC và GCC.

## [0.6.1] và trước đó

Chưa có changelog. Xem lịch sử git.
