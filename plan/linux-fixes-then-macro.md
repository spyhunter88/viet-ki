# Plan: Sửa bug Linux, rồi thêm Gõ tắt (macro)

> **Trạng thái: M1 xong. M2 xong trừ giao diện macOS.** Các điểm lệch so với
> plan gốc ghi ở hai mục "Kết quả" cuối tài liệu. Đáng chú ý nhất: M1.2 **buộc
> phải chạm** `core/` vì cách làm mô tả trong plan gốc sẽ gây mất chữ; và M2 cần
> **ba** dạng tra khoá chứ không phải hai.
>
> Đã phát hành thành **0.6.2**, kèm bản đồ nhiệt bàn phím (ngoài phạm vi plan
> này). Chi tiết ở `CHANGELOG.md`.
PLANNED DATE: 2026-08-14
STARTED DATE: 2026-08-14
COMPLETED DATE: 2026-08-14

Hai milestone tuần tự. M1 là sửa lỗi, không thêm tính năng, không chạm `core/`.
M2 là tính năng mới, làm trong `core/` rồi lan ra ba shell. Thứ tự này không
phải tùy ý: cơ chế hoàn tác của Gõ tắt (M2) dựa trên `Engine::onBackspace()`,
mà shell Linux hiện **không gọi** hàm đó — nên M1 là điều kiện để M2 chạy đúng
trên Linux.

Các hạng mục khác đã bàn (bảng mã TCVN3/VNI-Windows, VIQR thật, chuyển mã vùng
bôi đen, TSF, Fcitx5, CI) **không** thuộc plan này.

---

## Milestone 1 — Sửa shell Linux (2 bug + tài liệu)

Phạm vi: chỉ `linux/src/engine_ibus.cpp` và tài liệu. Không sửa `core/`, không
sửa Windows/macOS, không đổi format file cấu hình.

### M1.1 — `saveCoreConfig()` xoá mất cấu hình

**Hiện trạng** (`linux/src/engine_ibus.cpp:112-126`): mở file với
`std::ios::trunc` rồi chỉ ghi 4 khoá `method`, `tone`, `spellCheck`, `enabled`.

`loadCoreConfig()` (`engine_ibus.cpp:63-111`) lại **đọc được** cả
`lockWordAfterCancel` và `restoreAfterSpace`. Hậu quả: người dùng sửa tay hai
khoá đó trong `~/.config/vietki/config.ini`, rồi chỉ cần bấm bật/tắt tiếng Việt
hoặc đổi Telex/VNI từ menu panel IBus là `property_activate` gọi
`saveCoreConfig()` và **hai khoá bị xoá sạch**, âm thầm quay về mặc định.

`fixWholeWord` thì tệ hơn một bậc: `loadCoreConfig()` không đọc nó, nên trên
Linux nó luôn là mặc định `true` và không có cách nào tắt.

**Cách sửa**

1. Thêm nhánh đọc `fixwholeword` vào `loadCoreConfig()`, cạnh
   `lockwordaftercancel`, cùng style parse hiện có.
2. `saveCoreConfig()` ghi đủ mọi khoá `Config` có: `method`, `tone`,
   `spellCheck`, `enabled`, `lockWordAfterCancel`, `restoreAfterSpace`,
   `fixWholeWord`.
3. Ghi file theo kiểu **write-then-rename**: ghi ra `config.ini.tmp` cùng thư
   mục rồi `std::rename()`. `trunc` trực tiếp lên file đang dùng nghĩa là một
   lần crash giữa lúc ghi sẽ để lại file rỗng, và người dùng mất toàn bộ cấu
   hình. `rename()` trong cùng filesystem là atomic.

**Không làm trong M1**: giữ nguyên các section lạ (`[AppLoaiTru]`,
`[UngDungGame]`...) khi user copy `config.ini` từ Windows sang. Đó là round-trip
parser, phạm vi lớn hơn, và hiện chưa có ai gặp. Chỉ cần thêm một comment ở đầu
file ghi rõ file này do bản Linux sở hữu và các section khác sẽ bị bỏ.

### M1.2 — Backspace không đi qua `Engine::onBackspace()`

**Hiện trạng** (`engine_ibus.cpp:195-203`): `handleBackspace()` tự copy
`rawBuffer()`, `pop_back()`, `reset()`, rồi replay từng ký tự qua `onChar()`.

Hậu quả là Linux mất hai hành vi mà core đã có và đã được test:

- **Phase 6 restore-after-space** (`core/src/engine.cpp:120-141` và `183-215`):
  Space commit từ, Backspace ngay sau đó khôi phục lại buffer để sửa dấu tiếp.
  Trên Linux điều này không bao giờ xảy ra vì `handleBackspace()` return `FALSE`
  ngay khi `preedit()` rỗng — mà sau khi commit thì nó rỗng.
- **`fixWholeWord` reconstruction** (`engine.cpp:142-182` và `183-215`): xoá một
  glyph nhưng vẫn tiếp tục compose phần còn lại (`"được"` → Backspace → `"đượ"`,
  gõ tiếp vẫn đặt dấu đúng). Việc replay `raw_` thiếu một phím cho ra kết quả
  khác: nó lùi theo *phím đã bấm*, không theo *glyph trên màn hình*.

**Cách sửa**

`handleBackspace()` gọi `core->onBackspace()`, rồi diễn dịch kết quả sang mô
hình preedit thay vì mô hình backspace/inject:

```
KeyResult r = core->onBackspace();
// Core luôn trả swallow=false cho Backspace: nó đã tự cập nhật display_,
// và ở mô hình hook thì app tự xoá glyph. Ở mô hình preedit, ta vẽ lại
// preedit từ display_ mới.
```

Ba trạng thái cần phân biệt sau khi gọi:

| Sau `onBackspace()` | Việc phải làm | Trả về |
|---|---|---|
| `preedit()` không rỗng | `updatePreedit()` | `TRUE` (đã xử lý) |
| `preedit()` rỗng, trước đó **có** compose | ẩn preedit | `TRUE` |
| `preedit()` rỗng, trước đó **không** compose | không làm gì | `FALSE` (để app tự xoá) |

Nhánh Phase 6 là ca đặc biệt cần chú ý: `onBackspace()` khôi phục buffer từ
cache, tức là **trước** khi gọi thì `preedit()` rỗng nhưng **sau** khi gọi thì
không. Lúc đó text đã nằm trong app rồi (đã commit) cộng thêm một dấu cách. Nên
ở nhánh này phải: gọi `ibus_engine_delete_surrounding_text()` để xoá đúng
`display_.size() + 1` ký tự trong app, rồi mới dựng preedit. Cần
`ibus_engine_get_surrounding_text()` báo capability — **nếu client không hỗ trợ
surrounding text** (nhiều app Electron/Java không hỗ trợ) thì phải bỏ hẳn nhánh
restore: gọi `core->reset()` và return `FALSE`.

Đây là điểm rủi ro cao nhất của M1. Nếu việc dò capability không đáng tin, phương
án lùi là thêm một cờ để **tắt** `restoreAfterSpace` ở phía Linux và chỉ lấy
phần `fixWholeWord` — vẫn hơn hiện trạng, và không có nguy cơ xoá sai text của
người dùng.

### M1.3 — Tài liệu Linux đã lạc hậu

`docs/README.md` phần Linux vẫn mô tả kiến trúc XRecord/XTest + AppIndicator với
các trạng thái panel V/E/V+/V- — **kiến trúc đó không còn tồn tại** trong cây
nguồn. `README.md` gốc thì đúng nhưng liệt kê `[General]` chỉ có
`method, tone, spellCheck`, thiếu ba khoá còn lại.

Sửa cả hai, và ghi rõ trong README bảng khoá `[General]` đầy đủ sau M1.1, kèm câu
"các tính năng loại trừ theo app / hotkey / gaming không áp dụng trên Linux".

### Kiểm chứng M1

Máy hiện tại là Windows, **không build được target `ibus-engine-vietki`** (cần
`pkg_check_modules(ibus-1.0 glib-2.0 gobject-2.0)`, `CMakeLists.txt:123-137`).
Vậy nên:

- Phần logic thuần (parse/serialize config) tách được ra hàm không phụ thuộc
  IBus và test bằng `vietki_tests` trên Windows — làm được ngay.
- Phần IBus vfunc thì **chỉ review được bằng đọc code**, không chạy được. Tôi sẽ
  nói rõ điều này khi giao việc, không tuyên bố là đã verify.
- Checklist thử tay trên Ubuntu để bạn chạy: (a) sửa `restoreAfterSpace=false`,
  bật/tắt VN từ panel, mở lại file xem còn không; (b) gõ `duocj` → Backspace →
  gõ `w` xem có ra `được`; (c) gõ `chao ` rồi Backspace ngay, xem có khôi phục
  `chao` để sửa dấu; (d) lặp (c) trong gedit, VS Code và một app Java để soi
  đúng vấn đề surrounding-text.

---

## Milestone 2 — Gõ tắt (macro expansion)

### M2.1 — Hành vi đã chốt

| Câu hỏi | Quyết định |
|---|---|
| Kích hoạt khi nào | Khi **kết thúc từ**: Space + toàn bộ tập word-break sẵn có (`hook.cpp:91`, `EventTap.mm:173`). `vk,` → `vũ khí,` |
| Tra theo gì | Thử `display_` trước, không khớp thì thử `raw_`. Cho phép cả `đc=được` và `ddc=được` |
| Phân biệt hoa/thường | Tra case-insensitive. Kết quả suy từ cách gõ khoá: `vk`→`vũ khí`, `Vk`→`Vũ khí`, `VK`→`VŨ KHÍ` (chỉ upper toàn bộ khi khoá dài ≥2 và **mọi** chữ đều hoa) |
| Hoàn tác | Backspace ngay sau khi bung → trả lại khoá gốc, dùng lại cache Phase 6 |
| Khi app ở chế độ EN (V-/E) | **Không** bung. Gõ tắt là tính năng của chế độ tiếng Việt |
| Trong Gaming Mode | **Không** bung |
| Giá trị nhiều dòng | v1 **không** hỗ trợ. Một dòng, một `=` đầu tiên là dấu phân cách |
| Bộ từ mặc định | **Rỗng.** Không tự ý biến `ko` thành `không` khi user chưa khai |

Ghi chú tiện lợi phát sinh: phần lớn khoá viết tắt (`vk`, `ntn`, `bcnv`) không
phải âm tiết tiếng Việt hợp lệ, nên spell check sẵn có đã chuyển chúng sang
`LiteralLocked` và `display_ == raw_`. Nghĩa là ca phổ biến nhất tự động đúng,
không cần thêm cơ chế bảo vệ.

### M2.2 — API trong `core/`

**Không nhét bảng macro vào `struct Config`.** Hai lý do cụ thể:
`Engine::setConfig()` gọi `reset()` (`core/src/engine.cpp:24-29`), và `Config`
đang được copy tự do khắp nơi như một POD nhẹ (`Config cfg = self->core->config();`
tại `engine_ibus.cpp:341`). Gắn một map vào đó là copy cả map mỗi lần đổi một
checkbox.

Thay vào đó:

```cpp
// core/include/vietki/macro.h
namespace vietki {

// Bảng gõ tắt. Khoá lưu ở dạng chữ thường; giá trị giữ nguyên casing tác giả gõ.
class MacroTable {
public:
    void add(const std::u32string& key, const std::u32string& value);
    // Trả về con trỏ tới giá trị, hoặc nullptr. `key` được lower-case bên trong.
    const std::u32string* find(const std::u32string& key) const;
    bool empty() const;
    size_t size() const;
private:
    std::unordered_map<std::u32string, std::u32string> map_;
};

// Parse/serialize format `khoá=giá trị` UTF-8. Nằm trong core để cả ba shell
// dùng chung một parser duy nhất.
MacroTable parseMacroFile(const std::string& utf8Content);
std::string serializeMacroFile(const MacroTable& t);

} // namespace vietki
```

Trong `Config` chỉ thêm **một bool**:

```cpp
bool macroEnabled = true;  // bung gõ tắt ở word break
```

Và trên `Engine`:

```cpp
// Bảng do shell sở hữu; Engine chỉ giữ con trỏ đọc. shared_ptr để shell có thể
// nạp lại bảng (user bấm Lưu trong Settings) mà không phải reset engine.
void setMacros(std::shared_ptr<const MacroTable> macros);
```

**Điểm tra cứu**: một helper riêng, gọi từ hai chỗ trong `engine.cpp`:

- `onSpace()` — trước khi `reset()` và trước khi snapshot cache (`engine.cpp:120-141`)
- `onChar()` nhánh `isWordBreak` (`engine.cpp:62-119`)

Nó trả về `KeyResult{ swallow=false, backspaces=display_.size(), commit=value }`.
`swallow` để `false` một cách có chủ ý: phím kết thúc từ vẫn đi qua tự nhiên tới
app, không cần engine tự chèn dấu cách.

Cache Phase 6 được mở rộng thêm một field để hoàn tác biết phải trả về khoá:

```cpp
bool cachedWasMacro_ = false;
std::u32string cachedMacroKey_;  // chữ đã hiện trước khi bung ("vk")
```

Khi `onBackspace()` thấy `hasCommitCache_ && cachedWasMacro_`, nó trả về
`KeyResult{swallow=true, backspaces = <độ dài giá trị> + 1, commit = key}` —
xoá cả giá trị lẫn dấu cách, gõ lại khoá. Khác với nhánh Phase 6 thường (chỉ
`swallow=false`), vì ở đây thật sự phải sửa text.

### M2.3 — File từ điển

Tách khỏi `config.ini`. `windows/src/config.cpp:561` ghi lại **toàn bộ**
`config.ini` mỗi lần save; bảng macro thì user hay sửa tay, hay share, và có thể
lên vài trăm dòng.

```
# macro.txt — VietKi. UTF-8. Một dòng một mục.
# Dòng bắt đầu bằng # hoặc ; là comment. Dấu = đầu tiên là phân cách.
vk=vũ khí
đc=được
ntn=như thế nào
```

Vị trí, theo đúng tiền lệ từng nền tảng:

| Nền tảng | Đường dẫn |
|---|---|
| Windows | cạnh `VietKi.exe`, đúng chỗ `config.ini` (portable) |
| macOS | cạnh `config.ini` trong Application Support |
| Linux | `~/.config/vietki/macro.txt` |

Format `khoá=giá trị` trùng với bản export macro của UniKey, nên import là copy
file. Nếu format UniKey khác thực tế, viết một hàm chuyển ở lớp UI, không làm
bẩn parser trong core.

### M2.4 — Tích hợp shell

**Refactor bắt buộc, ảnh hưởng cả Windows và macOS.** Hiện cả hai shell dùng
`if (r.swallow)` làm cờ "có gì phải inject không":

- `windows/src/hook.cpp:234` và `272`
- `macos/src/EventTap.mm:295` và `339`

Macro cần inject **nhưng** vẫn để phím Space đi qua, tức `swallow=false` mà
`backspaces>0`. Nên tách hai khái niệm:

```cpp
if (r.backspaces || !r.commit.empty()) injectResult(...);
if (r.swallow) return 1;  // hoặc return nil trên macOS
```

Việc này **bảo toàn hành vi hiện tại**: `emitDiff()` (`engine.cpp:47-61`) chỉ đặt
`swallow=false` khi `backspaces==0` và `commit` đã được `clear()`, còn
`onBackspace()` luôn trả về `swallow=false` với commit rỗng. Không có đường nào
mà điều kiện mới nổ trong khi điều kiện cũ không nổ, ngoài chính macro.

Ba chỗ khác phải sửa:

1. **`onSpace()` hiện bị bỏ giá trị trả về.** `hook.cpp:246` chỉ gọi
   `eng->onSpace();` rồi `CallNextHookEx`; `EventTap.mm:310` y hệt. Phải nhận
   `KeyResult` và inject.
2. **Nhánh word-break cũng bị bỏ.** Trong `if (isWordBreakKey(...))`
   (`hook.cpp:250`) và `if (isWordBreakKeycode(kc))` (`EventTap.mm:314`),
   `eng->onChar(0, true)` được gọi và kết quả bị bỏ.
3. **Typing stats ghi sai.** `recordWordCommitted(eng->display())` được gọi
   **trước** `onSpace()` (`hook.cpp:245`), nên nó sẽ đếm khoá `vk` chứ không phải
   `vũ khí`. Chuyển xuống sau, hoặc chấp nhận và ghi chú.

**pasteMode** (`usePasteCompat` / gaming paste) cần một nhánh riêng: gọi
`resetPasteBaseline()` để flush, rồi `injectResultPaste(r.backspaces, r.commit)`.
Không dùng `pasteHandleKey()` vì hàm đó đồng bộ theo từng phím với
`eng->display()`, còn macro thì display và text trên màn hình cố tình lệch nhau.

**selection-replace** (browser omnibox, Notepad WinUI): đi qua
`injectResult(..., selectionReplace(st))` như bình thường. Cần thử tay vì
`backspaces` ở đây lớn hơn mọi ca hiện có — Shift+Left nhiều lần rồi ghi đè.

**Linux là chỗ nhẹ nhất.** Ở mô hình preedit không có backspace race: tại word
break, nếu macro khớp thì commit *giá trị* thay vì commit `preedit()`. Đúng một
nhánh `if` trong `commitAndReset()`. Nạp bảng: đọc `macro.txt` lúc
`ibus_vietki_engine_init()` (`engine_ibus.cpp:367-372`), cạnh
`loadCoreConfig()`. Nhánh hoàn tác thì phụ thuộc M1.2 — nếu M1.2 phải bỏ nhánh
surrounding-text thì Linux không có hoàn tác macro, chấp nhận được.

### M2.5 — Giao diện

**Windows** — thêm tab thứ 6 "Gõ tắt" vào `IDC_TAB`. Sửa `kTabCount = 5` →
`6` (`settings.cpp:294`), thêm id vào mảng `pageIds` trong `initTabs()`,
thêm `IDD_SETTINGS_MACRO` vào `resources.rc` + `resource.h`. Nội dung: ListView
hai cột (Khoá / Giá trị), các nút Thêm / Sửa / Xoá / Nhập từ file / Xuất ra file,
và một checkbox bật tắt tổng. Toàn bộ pattern quản lý list đã có sẵn ở tab
"Chơi game" (`refreshGamingList`, `updateActionButtons`) — tái dùng, đừng viết
mới.

**macOS** — `Settings.mm` đã có cấu trúc table + add/remove tương đương
(`updateRemoveButtonStates`, `excludedTable`), thêm một tab cùng kiểu.

**Linux** — không làm GUI trong plan này. Sửa `macro.txt` bằng tay, README ghi rõ
đường dẫn và format. Menu panel IBus thêm một toggle "Gõ tắt" thì rẻ, làm nếu
còn thời gian.

### M2.6 — Test

`tests/engine_tests.cpp` cần một harness mới. Harness hiện tại (`runConfig`, đầu
file) route Space qua `onChar(c, true)` và **bỏ hẳn `KeyResult` ở word
break** (`if (wb) { screen.push_back(c); continue; }`), nên nó không thể thấy
macro. Viết `runWithMacros()` gọi đúng `onSpace()` cho Space và xử lý
`backspaces`/`commit` ở mọi nhánh.

Ca test tối thiểu:

- Khoá thường: `vk ` → `vũ khí `
- Khoá cần telex: từ điển `đc=được`, gõ `ddc ` → `được ` (khớp qua `display_`)
- Khoá theo phím thô: từ điển `as=Anh Sơn`, gõ `as ` → `Anh Sơn ` (khớp qua
  `raw_`, dù `display_` là `á`)
- Hoa: `Vk ` → `Vũ khí `; `VK ` → `VŨ KHÍ `; `vK ` → `vũ khí ` (không upper)
- Word-break không phải Space: `vk,` → `vũ khí,`; `vk.` `vk!` `vk?` Tab Enter
- Hoàn tác: `vk ` rồi Backspace → `vk ` trở lại; Backspace lần hai thì xoá bình
  thường
- Không khớp: `vkx ` → `vkx ` nguyên vẹn
- Khoá trùng âm tiết tiếng Việt hợp lệ: từ điển `ma=máy ảnh`, gõ `ma ` → bung;
  nhưng `mà ` (gõ `maf `) **không** bung
- `macroEnabled=false` → không bung gì
- Bảng rỗng → mọi hành vi hiện có không đổi (regression)
- Parser: comment, dòng rỗng, thiếu `=`, `=` trong giá trị, khoá trùng lặp (mục
  sau thắng), khoảng trắng quanh `=`, BOM UTF-8 ở đầu file

---

## Thứ tự thực hiện

```
M1.1  config: đọc fixWholeWord, ghi đủ 7 khoá, write-then-rename   [nhỏ]
M1.2  Backspace: gọi onBackspace(), 3 nhánh preedit                [rủi ro cao]
M1.3  docs/README.md + README.md phần Linux                        [nhỏ]
  --- dừng, chờ bạn thử tay trên Ubuntu ---
M2.1  core: macro.h/.cpp, MacroTable, parser + test parser         [nhỏ]
M2.2  core: điểm tra ở onSpace/onChar, cache hoàn tác + test       [vừa]
M2.3  refactor điều kiện inject ở Windows + macOS (bảo toàn HV)     [nhỏ nhưng nhạy]
M2.4  Windows: nạp file, tab Settings, import/export               [lớn nhất]
M2.5  Linux: nạp file + nhánh commit giá trị                        [nhỏ]
M2.6  macOS: nạp file + tab Settings                                [không verify được]
```

## Rủi ro & giới hạn kiểm chứng

- **M1.2 surrounding-text** là rủi ro thật: xoá sai số ký tự nghĩa là ăn mất text
  của người dùng. Nếu dò capability không chắc chắn, chọn phương án lùi (bỏ nhánh
  restore trên Linux) thay vì đoán.
- **Không build được Linux và macOS trên máy này.** Windows build + `ctest` thì
  verify được đầy đủ. Với hai nền tảng kia tôi chỉ review code; sẽ nói rõ chứ
  không báo là đã test. Comment ở `macos/src/app.h:2-4` cũng đã tự nhận shell
  macOS chưa từng compile trong môi trường này.
- **Refactor M2.3 chạm hot path của cả hai shell.** Lập luận bảo toàn hành vi ở
  trên là dựa vào bất biến của `emitDiff()`; nếu bất biến đó đổi thì lập luận
  sập. Nên thêm một test khẳng định bất biến: `swallow==false` thì
  `backspaces==0 && commit.empty()`, trừ nhánh macro.
- **Phiên bản đang lệch 4 chỗ** (`windows/resources.rc` 0.6.1.0,
  `macos/Info.plist` 0.6.2, `linux/src/main.cpp` "0.6.1",
  `settings.cpp:1426` hardcode "VietKi 0.6.1"). Không thuộc plan này, nhưng khi
  release M2 sẽ phải chạm cả bốn — nêu ra để không quên.

---

## Kết quả M1

### Điểm lệch 1 — M1.2 phải chạm `core/`

Plan gốc nói "M1 không chạm `core/`" và "`handleBackspace()` gọi
`core->onBackspace()`". Cách đó **không an toàn**.

`onBackspace()` có hai nhánh cố tình `swallow=false` để **ứng dụng** tự xoá glyph
(`engine.cpp:183-215`): nhánh `fixWholeWord` tắt, và nhánh per-word override sau
2 lần Backspace liên tiếp. Ở mô hình hook thì đúng, vì chữ đã nằm trong app. Ở mô
hình preedit thì chữ **chưa** nằm trong app — nó ở preedit. Forward phím Backspace
đó đi nghĩa là app xoá ký tự **đứng trước** preedit, tức chữ đã commit trước đó.
Mất chữ, không phải hiển thị sai.

Nên thay vì gọi `onBackspace()`, đã thêm một API mới trong core:

- `struct PreeditBackspace { bool handled; std::u32string preedit, commit; }`
  (`core/include/vietki/engine.h`)
- `Engine::onBackspacePreedit()` (`core/src/engine.cpp`)

Nó không bao giờ giao việc xoá cho app. Ba nhánh: không compose → `handled=false`
(phím không phải của ta); `fixWholeWord` bật → rút preedit một glyph và tiếp tục
compose; `fixWholeWord` tắt → trả các glyph còn lại qua `commit`, đúng tinh thần
mô hình hook nơi phần chữ đó rời buffer và nằm trong app ("trên màn hình nhưng
ngoài buffer", mà bản preedit diễn đạt bằng commit).

`onBackspace()` **không bị sửa**, nên Windows/macOS không đổi hành vi.

### Điểm lệch 2 — Phase 6 restore-after-space không làm, và không thể làm như đã nghĩ

Plan gốc coi đây là ca rủi ro cao cần `delete_surrounding_text()`. Thực tế còn
chặn sớm hơn: **shell Linux không hề gọi `onSpace()`**. Space nằm trong switch
word-break của `process_key_event` và đi vào `commitAndReset()` →
`core->reset()`. Cache Phase 6 chưa bao giờ được tạo, nên `restoreAfterSpace`
hiện có đúng 0 tác dụng trên Linux — checklist thử tay (c) trong plan gốc không
thể pass dù sửa Backspace thế nào.

Quyết định: **không** làm nhánh này (đúng phương án lùi đã ghi trong plan).
`onBackspacePreedit()` chủ động xoá cache để không ai vô tình dùng.
`restoreAfterSpace` vẫn được đọc/ghi để round-trip file cấu hình không mất khoá,
và README + `docs/README.md` nói rõ nó chưa có hiệu lực trên Linux.

### Đã làm

| Việc | File |
|---|---|
| Tách format config.ini ra khỏi IBus/GLib để test được mọi nền tảng | `linux/src/config_ini.{h,cpp}` (mới) |
| Đọc thêm `fixWholeWord`; ghi đủ 7 khoá; header tự mô tả từng khoá | `linux/src/config_ini.cpp` |
| Ghi config atomic: `config.ini.tmp` + `rename()`, cảnh báo `g_warning` khi lỗi và giữ nguyên file cũ | `linux/src/engine_ibus.cpp` |
| API Backspace cho mô hình preedit | `core/include/vietki/engine.h`, `core/src/engine.cpp` |
| `handleBackspace()` dùng API mới; tách `commitText()` khỏi `commitAndReset()` | `linux/src/engine_ibus.cpp` |
| Bỏ mô tả XRecord/XTest/AppIndicator không còn tồn tại; bảng khoá `[General]` đầy đủ | `docs/README.md`, `README.md` |
| `config_ini.cpp` + 2 file test mới vào target `vietki_tests` | `CMakeLists.txt` |

### Đã kiểm chứng

Tốt hơn mức plan gốc dự kiến — máy này có WSL Ubuntu, nên Linux build được thật:

- `vietki_tests`: **81 test / 373 assertion, pass** trên cả MSVC (Windows) và
  g++ (WSL Ubuntu). Trước M1 là 53 test (37 engine + 16 gaming); thêm 17 test cho
  config (`tests/linux_config_tests.cpp`) và 11 test cho preedit
  (`tests/preedit_tests.cpp`).
- `ibus-engine-vietki` **compile và link sạch** với `-Wall -Wextra`, không
  warning, dùng header ibus thật (`libibus-1.0-dev` giải nén bằng `dpkg -x` vào
  `~/vietki-ibushdr/sysroot` trong WSL, không cần cài đặt hệ thống).
- `VietKi.exe` (Windows) vẫn build, xác nhận thay đổi trong `engine.h` không phá
  shell hook.

Test đáng chú ý nhất là hai ca "committed text is never touched while composing"
trong `tests/preedit_tests.cpp`: chúng gõ `xin `, compose `air` → `ải`, bấm
Backspace, rồi khẳng định phần `xin ` không bị sứt. Đó chính là bug mà cách làm
trong plan gốc sẽ tạo ra.

### Vẫn chưa kiểm chứng được

Không có phiên IBus thật trong WSL (không có ibus-daemon + desktop session), nên
**hành vi runtime chưa được thử**: preedit hiển thị, commit, và các vfunc
focus_in/focus_out. Checklist thử tay trên Ubuntu thật:

1. Sửa `fixWholeWord=false` trong `~/.config/vietki/config.ini`, bật/tắt tiếng
   Việt từ menu panel IBus, mở lại file — khoá phải còn.
2. Gõ `air` → thấy `ải`. Backspace → phải thành `ả` (trước M1 là `ai`). Gõ `i` →
   `ải`.
3. Gõ `xin ` rồi `air`, Backspace hai lần liên tiếp — `xin ` phải nguyên vẹn.
4. Lặp (2) và (3) trong gedit, VS Code, và một app Java/Electron.

---

## Kết quả M2

### Điểm lệch 1 — cần BA dạng tra khoá, không phải hai

Plan gốc chốt "thử `display_` trước, không khớp thì thử `raw_`". Test đầu tiên
cho ca `đc=được` **fail**, và lý do quan trọng: `đc` không thể là âm tiết tiếng
Việt (`dc` không phải onset hợp lệ), nên spell check revert cả từ về literal và
**màn hình hiện `ddc`**, không phải `đc`. Cả `display_` (`ddc`) lẫn `raw_`
(`ddc`) đều không khớp khoá `đc`.

Nghĩa là cách viết khoá mà người dùng tự nhiên nghĩ tới nhất sẽ **im lặng không
bao giờ chạy**. Nên `Engine::lookupMacro()` có dạng thứ ba: chạy lại
`processTelex`/`processVni` bỏ qua bước revert của spell check để lấy dạng
"composed" (`đc`), chỉ khi `mode_ == LiteralLocked` — ngoài trạng thái đó thì
dạng composed đã bằng `display_`. Nhờ vậy `đc=được` và `ddc=được` đều chạy, đúng
như đã hứa lúc bàn thiết kế.

### Điểm lệch 2 — phím mũi tên không được bung macro

Phát sinh khi nối shell: `isWordBreakKey()` (`hook.cpp:91`) gộp hai khái niệm
khác nhau — phím *kết thúc từ* (Tab, Enter, dấu câu) và phím chỉ *di chuyển con
trỏ hoặc huỷ* (mũi tên, Home/End, PageUp/Down, Esc, Delete, Insert). Cả hai đều
gọi `onChar(0, true)`, nên sau khi thêm macro thì bấm mũi tên trái sau khi gõ
`vk` sẽ viết lại thành `vũ khí` rồi mới di chuyển con trỏ. Không ai muốn thế.

Đã tách `endsWord()` ở cả ba shell: chỉ nhóm kết thúc từ mới đi qua
`onChar(0, true)`; nhóm di chuyển gọi `reset()`. Trên Linux là hai `switch` riêng
(`commitWordBreak` vs `commitAndReset`).

### Điểm lệch 3 — bỏ `setMacroEnabled()`, và sửa một lớp lỗi tiềm ẩn

Plan gốc dự kiến `Engine::setMacroEnabled(bool)` để bật/tắt không reset
composition. Viết ra rồi mới thấy Windows không cần: `gamingAppliesTo(app)` chỉ
đổi khi đổi app, mà lúc đó `applyResolvedState()` đã gọi `setConfig()` (vốn
reset). Nên đã **bỏ** API đó thay vì để lại API không ai dùng.

Trong lúc làm phát hiện một lớp lỗi thật: cả bốn chỗ khởi tạo `Config` đều dùng
positional aggregate init, nên mỗi lần `Config` thêm field mới ở cuối là field
đó **âm thầm về mặc định**, bỏ qua cài đặt của người dùng. macOS đã bị: nó chỉ
truyền tới `restoreAfterSpace`, tức `fixWholeWord` chưa bao giờ đọc từ config.
Đã chuyển cả bốn chỗ sang gán theo tên qua một hàm `engineConfig(bool modeVN)`
mỗi shell, nên field thêm sau này không lặng lẽ mất.

### Điểm lệch 4 — KHÔNG làm giao diện macOS

Plan gốc có M2.6 "macOS: nạp file + tab Settings" và đã ghi "[không verify
được]". Tôi **không** làm tab Settings cho macOS.

Lý do: `Settings.mm` là ~1000 dòng Objective-C, một tab có table +
thêm/sửa/xoá + nhập/xuất là vài trăm dòng nữa mà **không compile được lần nào**
trên máy này. Bạn đang dùng macOS, nên một bản macOS không build được còn tệ hơn
là chưa có giao diện. Tính năng vẫn **chạy đủ** trên macOS (nạp `macro.txt`,
bung, hoàn tác, khoá `macro_enabled` trong `config.ini`); chỉ thiếu trình sửa
bảng, dùng tay như Linux.

### Đã làm

| Việc | File |
|---|---|
| `MacroTable`, parser/serializer UTF-8, case folding tiếng Việt, `applyMacroCase` | `core/include/vietki/macro.h`, `core/src/macro.cpp` (mới) |
| `Config.macroEnabled`, `Engine::setMacros`, `lookupMacro` (3 dạng), `expandOnWordBreak`, `clearCommitCache` | `core/include/vietki/engine.h`, `core/src/engine.cpp` |
| Hoàn tác bằng Backspace, dùng lại slot cache Phase 6, độc lập `restoreAfterSpace` | `core/src/engine.cpp` |
| Tách "có gì cần inject" khỏi "có ăn phím gốc" (`executeInject`), nhận `KeyResult` từ `onSpace` và nhánh word-break, `endsWord` | `windows/src/hook.cpp`, `macos/src/EventTap.mm` |
| `macroPath`/`loadMacros`/`saveMacros` (ghi atomic), khoá `macro_enabled`, `engineConfig()` | `windows/src/config.cpp`, `windows/src/main.cpp`, `macos/src/main.mm` |
| Tab **Gõ tắt**: ListView 2 cột, Thêm/Sửa/Xoá + popup nhập, Nhập/Xuất tệp, ⓘ help, bật/tắt | `windows/src/settings.cpp`, `windows/resources.rc`, `windows/src/resource.h` |
| Nạp `macro.txt`, `commitWordBreak()` commit giá trị thay preedit | `linux/src/engine_ibus.cpp` |
| `core/src/macro.cpp` vào lib, 2 file test mới, link `comdlg32` | `CMakeLists.txt` |
| Mục "Gõ tắt" trong README, phần Linux trong `docs/README.md` | `README.md`, `docs/README.md` |

### Đã kiểm chứng

- `vietki_tests`: **128 test / 523 assertion, pass** trên cả MSVC và g++ (WSL).
  Thêm 19 test cho bảng/format (`tests/macro_tests.cpp`) và 28 test cho hành vi
  bung/hoàn tác trong engine (`tests/engine_macro_tests.cpp`).
- `VietKi.exe` build sạch, không warning, kể cả tab Settings mới.
- `ibus-engine-vietki` compile + link sạch với `-Wall -Wextra`.
- Có một test khẳng định bất biến `swallow=false ⇒ backspaces==0 && commit rỗng`
  (trừ nhánh macro) — chính là cơ sở để refactor điều kiện inject mà không đổi
  hành vi cũ. Nếu ai sửa `emitDiff()` làm sập bất biến đó, test nổ trước.

### Vẫn chưa kiểm chứng được

- **Không chạy thật lần nào.** Không gõ thử được: `VietKi.exe` là app tray, WSL
  không có phiên IBus, và macOS thì không build được ở đây.
- **File I/O của Windows/macOS** (`loadMacros`/`saveMacros`) chưa chạy; chỉ phần
  parse/serialize trong core là có test.
- **Toàn bộ shell macOS** vẫn chưa từng compile trong môi trường này.

Checklist thử tay trên Windows:

1. Mở cài đặt → tab **Gõ tắt** → Thêm `vk` = `vũ khí` → Lưu. Kiểm tra `macro.txt`
   xuất hiện cạnh `VietKi.exe`.
2. Gõ `vk` + dấu cách trong Notepad → `vũ khí `. Bấm Backspace ngay → về `vk`.
3. Gõ `vk,` → `vũ khí,`. Gõ `vkontakte ` → không bung.
4. Gõ `Vk␣` → `Vũ khí`. Gõ `VK␣` → `VŨ KHÍ`.
5. Thêm `đc` = `được`, gõ `ddc␣` → `được `.
6. Gõ `vk` rồi bấm mũi tên trái → **không** được bung.
7. Thử lại (2) trong Chrome (ô địa chỉ), Notepad mới của Win11, và một app trong
   `pasteCompatProcesses` (Teams/Outlook mới) — ba đường inject khác nhau.
8. Thêm app vào danh sách Chơi game, bật một chính sách game, gõ `vk␣` trong app
   đó → **không** được bung.
