# GTA VI — Persian Subtitles

[English](#english) | [فارسی](#فارسی)

---

## English

A standalone **Persian subtitles** plugin for **Grand Theft Auto VI** (VODKA native mod loader) — dialogue-only by default, with an optional full-game translation mode.

> **Note:** This repository does **not** contain any game files. You must provide your own legal copy of the game.

### Features

- **Subtitles only by default** (`mode = dialogue`) — keeps menus, HUD, button prompts, and hints in English (or set `mode = all` for full Persian text).
- **Original UI fonts preserved** — injects only the needed Persian glyphs at runtime so the game's English typography stays untouched.
- **Lightweight & editable** — ships with a compact ~14 MB `persian_subtitles.zip` containing a plain UTF-8 `subtitles.tsv`.
- **Drop-in standalone plugin** — zero changes required to `vodka`.

### Installation

1. Download **`gta6-persian-subtitles-v1.0.0.zip`** from [Releases](https://github.com/motixo/gta6-persian-subtitles/releases/latest).
2. Extract all 3 files into the **`mods`** folder next to `vodka.exe` (or your `LARP_MODS_DIR`):
   ```text
   mods/
   ├── persian_subtitles.dll
   ├── persian_subtitles.zip
   └── persian_subtitles.ini
   ```
3. Launch the game normally (make sure `LARP_NO_MODS` is not set to `1`).

### Settings (`persian_subtitles.ini`)

| Key | Default | Description |
| --- | --- | --- |
| `mode` | `dialogue` | `dialogue` = subtitles only · `all` = translate all matched game text |
| `swap_font` | `1` | `1` = merge Persian glyphs into original fonts · `0` = off |
| `pack_path` | *(empty)* | Auto-discovers `persian_subtitles.zip` beside the DLL |
| `debug_log` | `0` | `1` = write `persian_subtitles.log` beside the DLL |

<details>
<summary><b>Advanced: Editing Subtitles, Extra Filters, Building & Troubleshooting</b></summary>

#### Editing Subtitles
1. Unzip `persian_subtitles.zip`.
2. Edit `subtitles.tsv` in any UTF-8 editor (keep the `XXXXXXXX<TAB>text` format with no line breaks inside entries).
3. Re-zip `subtitles.tsv` and `persian_font.gfx` as `persian_subtitles.zip` beside the DLL.

#### Extra INI Filters
- `allow_caller` — `both` (default), `gettext`, or `textobj` (fallback heuristic mode).
- `allow_banks` / `deny_banks` — comma-separated bank IDs (decimal or `0x` hex).
- `allow_vtables` / `deny_vtables` — comma-separated vtable RVAs.

#### Building from Source (Linux cross-compile)
Requirements: `clang`, `llvm-lib`, `lld-link`.

```bash
# Build DLL (set MODS_DIR=... to auto-install)
bash build.sh

# Run host unit tests
clang -O2 -Wall -Wextra -Werror -std=c11 \
  mem.c pack.c gfx_merge.c zip_pack.c filter.c tests/test_host.c -o /tmp/test_host
/tmp/test_host
```

#### Troubleshooting
Set `debug_log = 1` in `persian_subtitles.ini`, launch the game once, and check `persian_subtitles.log` inside `mods/` for:
- `loaded persian_subtitles.zip`
- `all hooks active and ready`
- `font merge OK: orig_fonts=17 matched=17 modified=17 ...`

</details>

### Credits & License

- Translation data & Persian glyphs come from the community **GTA VI PS5 Persian Patch v1.1.0** authors.
- Built for the **VODKA** native mod loader.
- Licensed under [MIT](LICENSE). Unofficial project, not affiliated with Rockstar Games or Take-Two Interactive. No game files are included.

---

## فارسی

یک پلاگین مستقل **زیرنویس فارسی** برای **Grand Theft Auto VI** (لودر مود بومی **VODKA**) — به‌صورت پیش‌فرض فقط زیرنویس دیالوگ‌ها، با قابلیت اختیاری ترجمه کل متن بازی.

> **توجه:** این مخزن شامل **هیچ‌یک از فایل‌های بازی نیست** و باید کپی قانونی بازی را خودتان داشته باشید.

### ویژگی‌ها

- **پیش‌فرض فقط زیرنویس دیالوگ‌ها** (`mode = dialogue`) — منوها، HUD، دکمه‌ها و هینت‌ها انگلیسی می‌مانند (با `mode = all` کل بازی فارسی می‌شود).
- **حفظ فونت اصلی UI** — فقط گلیف‌های فارسی موردنیاز در زمان اجرا اضافه می‌شوند تا فونت انگلیسی بازی دست‌نخورده بماند.
- **سبک و قابل‌ویرایش** — همراه با فایل فشرده `persian_subtitles.zip` (~۱۴ مگابایت) شامل فایل متنی UTF-8 به نام `subtitles.tsv`.
- **نصب ساده و مستقل** — بدون هیچ تغییری در فایل‌های `vodka`.

### نصب

1. فایل **`gta6-persian-subtitles-v1.0.0.zip`** را از بخش [Releases](https://github.com/motixo/gta6-persian-subtitles/releases/latest) دانلود کنید.
2. هر ۳ فایل را داخل پوشه **`mods`** کنار `vodka.exe` (یا مسیر `LARP_MODS_DIR`) قرار دهید:
   ```text
   mods/
   ├── persian_subtitles.dll
   ├── persian_subtitles.zip
   └── persian_subtitles.ini
   ```
3. بازی را عادی اجرا کنید (مطمئن شوید `LARP_NO_MODS=1` نباشد).

### تنظیمات (`persian_subtitles.ini`)

| کلید | پیش‌فرض | توضیح |
| --- | --- | --- |
| `mode` | `dialogue` | `dialogue` = فقط زیرنویس · `all` = ترجمه کل متن‌های بازی |
| `swap_font` | `1` | `1` = افزودن گلیف‌های فارسی به فونت اصلی · `0` = غیرفعال |
| `pack_path` | *(خالی)* | پیدا کردن خودکار `persian_subtitles.zip` کنار DLL |
| `debug_log` | `0` | `1` = ثبت لاگ `persian_subtitles.log` کنار DLL |

<details>
<summary><b>پیشرفته: ویرایش زیرنویس، فیلترهای اضافه، بیلد از سورس و عیب‌یابی</b></summary>

#### ویرایش زیرنویس‌ها
1. فایل `persian_subtitles.zip` را از حالت فشرده خارج کنید.
2. فایل `subtitles.tsv` را با هر ادیتور UTF-8 ویرایش کنید (قالب `XXXXXXXX<TAB>متن` بدون خط جدید داخل متن حفظ شود).
3. دو فایل `subtitles.tsv` و `persian_font.gfx` را دوباره با نام `persian_subtitles.zip` زیپ کرده و کنار DLL بگذارید.

#### فیلترهای اضافه در INI
- `allow_caller` — یکی از مقادیر `both` (پیش‌فرض)، `gettext` یا `textobj`.
- `allow_banks` / `deny_banks` — لیست شماره بانک‌ها با کاما (دهدهی یا هگز با `0x`).
- `allow_vtables` / `deny_vtables` — لیست RVA جدول‌های vtable با کاما.

#### بیلد از سورس (روی لینوکس)
پیش‌نیازها: `clang`، `llvm-lib`، `lld-link`.

```bash
# بیلد DLL (برای نصب خودکار می‌توانید MODS_DIR=... بدهید)
bash build.sh

# اجرای تست‌های واحد روی هاست
clang -O2 -Wall -Wextra -Werror -std=c11 \
  mem.c pack.c gfx_merge.c zip_pack.c filter.c tests/test_host.c -o /tmp/test_host
/tmp/test_host
```

#### عیب‌یابی
در `persian_subtitles.ini` مقدار `debug_log = 1` بگذارید، بازی را یک بار اجرا کنید و در `persian_subtitles.log` (داخل پوشه `mods/`) وجود این خطوط را ببینید:
- `loaded persian_subtitles.zip`
- `all hooks active and ready`
- `font merge OK: orig_fonts=17 matched=17 modified=17 ...`

</details>

### قدردانی و مجوز

- داده‌های ترجمه و گلیف‌های فارسی از **پچ فارسی نسخه PS5 بازی GTA VI (v1.1.0)** هستند.
- ساخته‌شده برای لودر مود بومی **VODKA**.
- منتشرشده تحت مجوز [MIT](LICENSE)؛ پروژه غیررسمی است، وابستگی به Rockstar Games یا Take-Two Interactive ندارد و هیچ فایل بازی در آن نیست.
