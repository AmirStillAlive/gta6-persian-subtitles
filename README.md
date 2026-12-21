# GTA VI — Persian Dialogue-Only Subtitles (`persian_subtitles.dll`)

[English](#english) | [فارسی](#فارسی)

---

## English

A standalone Windows x64 DLL plugin for **Grand Theft Auto VI** (VODKA native mod loader) that translates **only spoken dialogue subtitles** into Persian while keeping menus, HUD, button prompts, interaction choices, hints, and original English UI fonts completely untouched.

> **Note:** This repository does **not** contain any game files. You must provide your own legally owned copy of the game.

### Features

- **Dialogue-only translation** — Hooks `BuildSubtitleText` directly so menus, HUD labels, button prompts, interaction choices (e.g. `Sure...`, `Taunt`), tips, and hints stay 100% English.
- **100% original GTA VI UI fonts** — Merges only the required Persian glyphs into all 17 original Scaleform `DefineFont3` fonts at runtime (`FormatMemoryUrl` / `BuildURL`), preserving every original Latin glyph shape, advance, kerning pair, and line metric (`ascent`/`descent`/`leading`).
- **Compact standard data pack (`persian_subtitles.zip`, ~14 MB)** — Replaces the 197 MB PS5 `.elf` payload with a standard ZIP containing:
  - `subtitles.tsv` — plain UTF-8 tab-separated dictionary (`KEY_HASH<TAB>Persian text`, 553,090 entries, editable in any text editor).
  - `persian_font.gfx` — stripped Scaleform `GFX` containing only the Persian glyphs actually used in `subtitles.tsv` (~683 KB raw).
- **Standalone & zero-CRT** — Pure C compiled without a C runtime; imports strictly from `KERNEL32.dll` and requires no modifications to `vodka`.

### Installation

1. Download **`gta6-persian-subtitles-v1.0.0.zip`** from [Releases](https://github.com/motixo/gta6-persian-subtitles/releases/latest).
2. Extract all 3 files into the **`mods`** folder next to `vodka.exe` (for example `<vodka_dir>\mods\`), or into whatever directory your `LARP_MODS_DIR` environment variable points to:
   - `persian_subtitles.dll`
   - `persian_subtitles.zip`
   - `persian_subtitles.ini`
3. Launch the game normally (make sure `LARP_NO_MODS` is not set to `1`).

### Configuration (`persian_subtitles.ini`)

| Key | Default | Description |
| --- | --- | --- |
| `mode` | `dialogue` | `dialogue` = spoken subtitles only; `all` = translate all matched text entries |
| `pack_path` | *(empty)* | Leave empty to auto-discover `persian_subtitles.zip` (then `.trp` / `.elf`) beside the DLL |
| `swap_font` | `1` | `1` = merge Persian glyphs into original Scaleform fonts at runtime; `0` = disable |
| `debug_log` | `0` | `1` = write `persian_subtitles.log` beside the DLL for diagnostics |
| `allow_caller` | `both` | Optional caller filter in fallback heuristic mode (`both`, `gettext`, `textobj`) |
| `allow_banks` / `deny_banks` | *(empty)* | Optional comma-separated bank ID overrides (decimal or `0x` hex) |
| `allow_vtables` / `deny_vtables` | *(empty)* | Optional comma-separated vtable RVA overrides |

### Editing Subtitles

1. Unzip `persian_subtitles.zip`.
2. Edit `subtitles.tsv` in any UTF-8 editor (VS Code, Notepad++, etc.). Keep the `XXXXXXXX<TAB>text` format (8 hex digits, one tab, pre-shaped UTF-8 Persian text, no literal newlines inside entries).
3. Re-zip `subtitles.tsv` and `persian_font.gfx` back into `persian_subtitles.zip` and place it beside `persian_subtitles.dll`.

### Building from Source (Linux cross-compile)

Requirements: `clang`, `llvm-lib`, `lld-link`, `python3`, `unzip`.

```bash
# Build persian_subtitles.dll (set MODS_DIR=... to auto-install into your mods folder)
bash build.sh

# Optionally rebuild persian_subtitles.zip from the PS5 Persian Patch ELF
bash tools/build_zip.sh /path/to/GTA-VI-PS5-Persian-Patch-v1.1.0.elf

# Run host unit tests
clang -O2 -Wall -Wextra -Werror -std=c11 \
  mem.c pack.c gfx_merge.c zip_pack.c filter.c tests/test_host.c -o /tmp/test_host
/tmp/test_host
```

### Troubleshooting

Set `debug_log = 1` in `persian_subtitles.ini`, run the game once, and check `persian_subtitles.log` in the same `mods` folder for:

- `loaded persian_subtitles.zip`
- `all hooks active and ready`
- `font merge OK: orig_fonts=17 matched=17 modified=17 ...`

### Credits & Disclaimer

- Persian translation data and glyphs originate from the community **GTA VI PS5 Persian Patch v1.1.0** authors.
- Built for the **VODKA** native mod loader (`mods/`).
- Code in this repository is licensed under the [MIT License](LICENSE). This project is unofficial and not affiliated with Rockstar Games or Take-Two Interactive.
- This repository does not include any game files; you must own and supply a legal copy of the game.

---

## فارسی

یک پلاگین مستقل ویندوز (x64 DLL) برای **Grand Theft Auto VI** (قابل اجرا با لودر مود بومی **VODKA**) که **فقط زیرنویس دیالوگ‌ها** را به فارسی ترجمه می‌کند و منوها، HUD، دکمه‌ها، گزینه‌های تعامل، هینت‌ها و **فونت اصلی انگلیسی UI** را کاملاً دست‌نخورده نگه می‌دارد.

> **توجه:** این مخزن شامل **هیچ‌یک از فایل‌های بازی نیست** و برای استفاده باید کپی قانونی بازی را خودتان داشته باشید.

### ویژگی‌ها

- **فقط زیرنویس دیالوگ‌ها** — با هوک مستقیم تابع `BuildSubtitleText`، منوها، لیبل‌های HUD، دکمه‌ها، گزینه‌های تعامل (مثل `Sure...` و `Taunt`) و راهنماها ۱۰۰٪ انگلیسی می‌مانند.
- **حفظ کامل فونت اصلی بازی** — هنگام اجرای بازی، فقط گلیف‌های فارسی موردنیاز به هر ۱۷ فونت اصلی Scaleform (`DefineFont3`) اضافه می‌شوند؛ شکل حروف انگلیسی، فاصله‌گذاری، `kerning` و ارتفاع خطوط دقیقاً همان فونت اصلی GTA VI باقی می‌ماند.
- **بسته سبک و استاندارد (`persian_subtitles.zip`، حدود ۱۴ مگابایت)** — جایگزین فایل ۱۹۷ مگابایتی `.elf` پلی‌استیشن ۵ شده است و شامل این دو فایل است:
  - `subtitles.tsv` — دیکشنری متنی استاندارد UTF-8 (قابل بازکردن و ویرایش در هر ادیتوری مثل VS Code یا Notepad++، شامل `553,090` ورودی).
  - `persian_font.gfx` — فایل فونت بهینه‌شده فقط با گلیف‌های فارسی واقعاً استفاده‌شده (~۶۸۳ کیلوبایت خام).
- **مستقل و سبک (Zero-CRT)** — نوشته‌شده به زبان C خالص، ایمپورت‌ها فقط از `KERNEL32.dll`، بدون هیچ تغییری در فایل‌های `vodka`.

### آموزش نصب

1. فایل **`gta6-persian-subtitles-v1.0.0.zip`** را از بخش [Releases](https://github.com/motixo/gta6-persian-subtitles/releases/latest) دانلود کنید.
2. هر ۳ فایل داخل آن را در پوشه **`mods`** کنار `vodka.exe` (مثلاً `<vodka_dir>\mods\`) یا در مسیری که متغیر محیطی `LARP_MODS_DIR` به آن اشاره می‌کند کپی کنید:
   - `persian_subtitles.dll`
   - `persian_subtitles.zip`
   - `persian_subtitles.ini`
3. بازی را به‌صورت عادی اجرا کنید (مطمئن شوید `LARP_NO_MODS=1` تنظیم نشده باشد).

### تنظیمات (`persian_subtitles.ini`)

| کلید | پیش‌فرض | توضیح |
| --- | --- | --- |
| `mode` | `dialogue` | `dialogue` = فقط زیرنویس دیالوگ‌ها؛ `all` = ترجمه همه رشته‌های منطبق |
| `pack_path` | *(خالی)* | خالی بماند تا `persian_subtitles.zip` (و سپس `.trp` / `.elf`) کنار DLL خودکار پیدا شود |
| `swap_font` | `1` | `1` = ترکیب گلیف‌های فارسی با فونت اصلی بازی؛ `0` = غیرفعال |
| `debug_log` | `0` | `1` = ساخت فایل لاگ `persian_subtitles.log` کنار DLL برای عیب‌یابی |
| `allow_caller` | `both` | فیلتر اختیاری در حالت هیوریستیک (`both`، `gettext`، `textobj`) |
| `allow_banks` / `deny_banks` | *(خالی)* | لیست اختیاری شماره بانک‌ها (دهدهی یا هگز با `0x`) |
| `allow_vtables` / `deny_vtables` | *(خالی)* | لیست اختیاری RVA جدول‌های vtable |

### ویرایش زیرنویس‌ها

1. فایل `persian_subtitles.zip` را استخراج (Unzip) کنید.
2. فایل `subtitles.tsv` را با یک ادیتور UTF-8 ویرایش کنید. قالب هر خط را به‌صورت `XXXXXXXX<TAB>متن` (۸ رقم هگز، یک Tab و متن فارسی شکل‌دهی‌شده UTF-8 بدون خط جدید داخل متن) حفظ کنید.
3. دو فایل `subtitles.tsv` و `persian_font.gfx` را دوباره با نام `persian_subtitles.zip` زیپ کرده و کنار `persian_subtitles.dll` قرار دهید.

### بیلد از سورس (روی لینوکس)

پیش‌نیازها: `clang`، `llvm-lib`، `lld-link`، `python3`، `unzip`.

```bash
# بیلد persian_subtitles.dll (برای نصب خودکار می‌توانید MODS_DIR=... بدهید)
bash build.sh

# ساخت اختیاری persian_subtitles.zip از فایل ELF پچ فارسی PS5
bash tools/build_zip.sh /path/to/GTA-VI-PS5-Persian-Patch-v1.1.0.elf

# اجرای تست‌های واحد روی هاست
clang -O2 -Wall -Wextra -Werror -std=c11 \
  mem.c pack.c gfx_merge.c zip_pack.c filter.c tests/test_host.c -o /tmp/test_host
/tmp/test_host
```

### عیب‌یابی

در فایل `persian_subtitles.ini` مقدار `debug_log = 1` را قرار دهید، یک بار بازی را اجرا کنید و در `persian_subtitles.log` (داخل پوشه `mods`) وجود این خطوط را بررسی کنید:

- `loaded persian_subtitles.zip`
- `all hooks active and ready`
- `font merge OK: orig_fonts=17 matched=17 modified=17 ...`

### قدردانی و سلب مسئولیت

- داده‌های ترجمه فارسی و گلیف‌های فونت از **پچ فارسی نسخه PS5 بازی GTA VI (v1.1.0)** گرفته شده‌اند.
- این پلاگین برای لودر مود **VODKA** (`mods/`) طراحی شده است.
- کدهای این مخزن تحت مجوز [MIT](LICENSE) منتشر شده‌اند. این پروژه غیررسمی است و هیچ وابستگی به Rockstar Games یا Take-Two Interactive ندارد.
- این مخزن شامل هیچ‌یک از فایل‌های بازی نیست و باید کپی قانونی بازی را خودتان در اختیار داشته باشید.
