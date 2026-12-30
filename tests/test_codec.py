#!/usr/bin/env python3
"""Standalone unit tests for tools/motixo_codec.py (zero external files or deps)."""
from __future__ import annotations

import argparse
import contextlib
import io
import pathlib
import sys
import tempfile
import unittest
import zipfile

TOOLS_DIR = pathlib.Path(__file__).resolve().parent.parent / 'tools'
if str(TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR))

import motixo_codec as codec


class TestMotixoCodec(unittest.TestCase):
    def assert_roundtrip(self, logical: str, expected_visual: str | None = None) -> None:
        encoded = codec.encode_line(logical)
        if expected_visual is not None:
            self.assertEqual(encoded, expected_visual)
        decoded = codec.decode_line(encoded)
        self.assertEqual(decoded, logical)
        self.assertEqual(codec.encode_line(decoded), encoded)

    def test_basic_shaping_and_arabic_normalization(self) -> None:
        # Non-left-joining letters (ا د ذ ر ز ژ و) stay disconnected from the following letter.
        self.assertEqual(codec.encode_line('دروازه'), '\uFEE9\uFEAF\uFE8D\uFEED\uFEAD\uFEA9')
        self.assert_roundtrip('دروازه')
        # Arabic ك and ي normalize to Farsi ک and ی presentation forms.
        self.assertEqual(codec.encode_line('كيميا'), codec.encode_line('کیمیا'))
        self.assertEqual(codec.decode_line(codec.encode_line('كيميا')), 'کیمیا')
        # Dual-join shaping across isolated/initial/medial/final forms.
        self.assert_roundtrip('پژمان چمدان گذاشت')

    def test_lam_alef_ligatures(self) -> None:
        # سلام -> ﻡﻼﺳ (final Lam-Alef U+FEFC), بالا -> ﻻﺎﺑ (isolated Lam-Alef U+FEFB).
        self.assert_roundtrip('سلام', '\uFEE1\uFEFC\uFEB3')
        self.assert_roundtrip('بالا', '\uFEFB\uFE8E\uFE91')
        self.assert_roundtrip('الان', '\uFEE5\uFEFB\uFE8D')
        self.assert_roundtrip('الآن', '\uFEE5\uFEF5\uFE8D')
        # Final لآ decomposes to medial ل (U+FEE0) + final آ (U+FE82), avoiding missing U+FEF6.
        self.assert_roundtrip('ملآن', '\uFEE5\uFE82\uFEE0\uFEE3')
        # Isolated لأ decomposes to initial ل (U+FEDF) + final أ (U+FE84), avoiding missing U+FEF7.
        self.assert_roundtrip('لأ', '\uFE84\uFEDF')
        # Final لأ uses U+FEF8 (present in persian_font.gfx).
        self.assert_roundtrip('ملأ', '\uFEF8\uFEE3')
        # لإ falls back to لا ligature (U+FEFB) because U+FEF9/U+FEFA are absent from persian_font.gfx.
        self.assertEqual(codec.encode_line('لإ'), '\uFEFB')
        # Explicitly verify none of the 8 glyphs absent from persian_font.gfx can be emitted.
        absent = set('\uFE87\uFE88\uFE8A\uFE94\uFEF6\uFEF7\uFEF9\uFEFA')
        emitted = {
            ch
            for table in (codec.SHAPES, codec.LAM_ALEF)
            for entry in table.values()
            for item in entry
            if item is not None
            for ch in item
        }
        self.assertEqual(emitted & absent, set())

    def test_zwnj_recovery_and_no_false_zwnj(self) -> None:
        for word in ('می\u200cکنم', 'هیچ\u200cوقت', 'سه\u200cتا', 'خانه\u200cهای', 'مصاحبه\u200cای'):
            encoded = codec.encode_line(word)
            self.assertNotIn('\u200c', encoded)
            self.assertEqual(codec.decode_line(encoded), word)
        for plain in ('ماهی', 'تنها', 'رها', 'نگاهی'):
            decoded = codec.decode_line(codec.encode_line(plain))
            self.assertEqual(decoded, plain)
            self.assertNotIn('\u200c', decoded)

    def test_diacritics_including_across_zwnj(self) -> None:
        for sample in ('کاملاً', 'نقطه\u0654', 'ظاهراً', 'کتابِ من', 'متصل\u200cشُده', 'قوّتِ قلب'):
            self.assert_roundtrip(sample)
        # Ensure diacritics do not break presentation-form ZWNJ recovery.
        enc = codec.encode_line('می\u064E\u200cرود')
        self.assertNotIn('\u200c', enc)
        self.assertEqual(codec.decode_line(enc), 'می\u064E\u200cرود')

    def test_hamza_and_tatweel(self) -> None:
        # شیء encodes to ﺀﯿﺷ (hamza joins on the right).
        self.assert_roundtrip('شیء', '\uFE80\uFBFF\uFEB7')
        # Tatweel (U+0640) does NOT join adjacent letters.
        self.assertEqual(codec.encode_line('نـ...'), '...\u0640\uFEE5')
        self.assert_roundtrip('صـ-صدام')

    def test_bracket_and_guillemet_mirroring(self) -> None:
        self.assert_roundtrip('(آزمایش)')
        self.assert_roundtrip('[متن]')
        self.assert_roundtrip('«نقل\u200cقول»')
        enc = codec.encode_line('(آزمایش)')
        self.assertTrue(enc.startswith('(') and enc.endswith(')'))

    def test_ascii_numbers_codes_and_acronyms(self) -> None:
        for sample in ('615', '442، 10-29', 'این پیام از مرکز ABC رسید.', 'فروشگاه 24/7 باز است.'):
            self.assert_roundtrip(sample)
        self.assertIn('ABC', codec.encode_line('مرکز ABC'))
        self.assertIn('10-29', codec.encode_line('کد 10-29'))

    def test_persian_digits_decimals_and_thousands(self) -> None:
        # Persian digits stay forward; ٬ and ٫ keep UBA-reversed numeric segments round-trippable.
        for sample in ('۶۱۵', '۰۴', '۴۳۱٬۵۱۲', '۱٫۵', 'نسخهٔ ۲٫۰'):
            self.assert_roundtrip(sample)
        self.assertIn('۶۱۵', codec.encode_line('۶۱۵، پیام دریافت شد.'))
        self.assertEqual(codec.encode_line('۴۳۱٬۵۱۲'), '۵۱۲٬۴۳۱')
        self.assertEqual(codec.encode_line('۱٫۵'), '۵٫۱')

    def test_protected_game_tags(self) -> None:
        samples = (
            '~sl:0:2.41~جملهٔ اول آزمایشی.~sl:0.66~جملهٔ دوم آزمایشی.',
            'خط اول~n~خط دوم',
            'متن ~b~برجسته~b~ و ~o~رنگی~s~ اینجا.',
            'برای لغو، ~INPUT_FRONTEND_CANCEL~ را بزن.',
            'برای حرکت از ~INPUTGROUP_MOVE|PromptId=CTX_CONTROL,Gutter~ استفاده کن.',
            '~BLIP_STYLE_LOCK~ قفل است.',
            '~BLIP_~1~~ آیتم باقی مانده.',
            'امتیاز: ~1~ از ~2~',
            '~tone~[آزمایش]~tone~',
        )
        for sample in samples:
            self.assert_roundtrip(sample)
            enc = codec.encode_line(sample)
            for tag in codec.PROTECTED_RE.findall(sample):
                self.assertIn(tag, enc)

    def test_social_handles_and_hashtags(self) -> None:
        samples = (
            'شناسهٔ آزمایشی @user_22 است.',
            '«@Handle45» را ببین.',
            'برچسب\u200cها: #tag1، #tag2 و #tag3.',
        )
        for sample in samples:
            self.assert_roundtrip(sample)

    def test_pure_ascii_and_punctuation_untouched(self) -> None:
        for sample in ('~1~ / ~2~', '100%', 'ABC-123'):
            self.assertEqual(codec.encode_line(sample), sample)
            self.assertEqual(codec.decode_line(sample), sample)

    def test_end_to_end_cli_workflow(self) -> None:
        rows = [
            ('00000001', 'سلام دنیا!'),
            ('00000002', 'برای ادامه، ~INPUT_FRONTEND_ACCEPT~ را بزن (آزمایش ۱٫۵).'),
            ('00000003', '«@SampleUser» با #demo و ۴۳۱٬۵۱۲ امتیاز.'),
        ]
        raw_tsv = '\n'.join(f'{h}\t{codec.encode_line(t)}' for h, t in rows) + '\n'
        fake_font = b'GFX-DUMMY-FONT-DATA-12345'

        with tempfile.TemporaryDirectory() as tmpdir:
            tmp = pathlib.Path(tmpdir)
            base_zip = tmp / 'persian_subtitles.zip'
            with zipfile.ZipFile(base_zip, 'w', compression=zipfile.ZIP_DEFLATED) as zf:
                zf.writestr('subtitles.tsv', raw_tsv.encode('utf-8'))
                zf.writestr('persian_font.gfx', fake_font)

            # Verify original synthetic zip round-trips 100%.
            with contextlib.redirect_stdout(io.StringIO()):
                self.assertEqual(
                    codec.cmd_verify(argparse.Namespace(inp=str(base_zip), allow_mismatches=0)),
                    0,
                )

            # Decode to editable logical UTF-8 TSV.
            decoded_tsv = tmp / 'decoded.tsv'
            with contextlib.redirect_stdout(io.StringIO()):
                self.assertEqual(
                    codec.cmd_decode(argparse.Namespace(inp=str(base_zip), out=str(decoded_tsv), en_fa=None)),
                    0,
                )
            decoded_lines = decoded_tsv.read_text(encoding='utf-8').splitlines()
            self.assertEqual(decoded_lines, [f'{h}\t{t}' for h, t in rows])

            # Edit one line and re-encode into a drop-in zip preserving font bytes and untouched entries.
            edited_text = 'سلام دوباره! متن ویرایش\u200cشده.'
            edited_tsv = tmp / 'edited.tsv'
            edited_tsv.write_text(f'00000001\t{edited_text}\n', encoding='utf-8')
            rebuilt_tsv = tmp / 'subtitles-rebuilt.tsv'
            rebuilt_zip = tmp / 'persian_subtitles_rebuilt.zip'
            with contextlib.redirect_stdout(io.StringIO()):
                self.assertEqual(
                    codec.cmd_encode(
                        argparse.Namespace(
                            inp=str(edited_tsv),
                            out=str(rebuilt_tsv),
                            base_zip=str(base_zip),
                            out_zip=str(rebuilt_zip),
                        )
                    ),
                    0,
                )

            with zipfile.ZipFile(rebuilt_zip) as zout:
                self.assertEqual(zout.read('persian_font.gfx'), fake_font)
                rebuilt_map = dict(
                    line.split('\t', 1)
                    for line in zout.read('subtitles.tsv').decode('utf-8').splitlines()
                )
            self.assertEqual(list(rebuilt_map.keys()), [h for h, _ in rows])
            self.assertEqual(codec.decode_line(rebuilt_map['00000001']), edited_text)
            self.assertEqual(codec.decode_line(rebuilt_map['00000002']), rows[1][1])
            self.assertEqual(codec.decode_line(rebuilt_map['00000003']), rows[2][1])

    def test_utf8_bom_and_crlf_input(self) -> None:
        base_rows = [('00000001', 'متن قبلی'), ('00000002', 'خط دوم')]
        base_tsv = '\n'.join(f'{h}\t{codec.encode_line(t)}' for h, t in base_rows) + '\n'
        edited_text = 'متن جدید با BOM'
        with tempfile.TemporaryDirectory() as tmpdir:
            tmp = pathlib.Path(tmpdir)
            base_zip = tmp / 'base.zip'
            with zipfile.ZipFile(base_zip, 'w', compression=zipfile.ZIP_DEFLATED) as zf:
                zf.writestr('subtitles.tsv', ('\ufeff' + base_tsv).encode('utf-8'))
                zf.writestr('persian_font.gfx', b'GFX')

            edited_tsv = tmp / 'edited.tsv'
            # Simulate Windows Notepad UTF-8 BOM + CRLF line endings.
            edited_tsv.write_bytes(f'\ufeff00000001\t{edited_text}\r\n\r\n'.encode('utf-8'))
            out_tsv = tmp / 'out'
            out_zip = tmp / 'nested' / 'persian_subtitles.zip'
            with contextlib.redirect_stdout(io.StringIO()):
                rc = codec.cmd_encode(
                    argparse.Namespace(
                        inp=str(edited_tsv),
                        out=str(out_tsv),
                        base_zip=str(base_zip),
                        out_zip=str(out_zip),
                    )
                )
            self.assertEqual(rc, 0)
            raw_out = out_tsv.read_bytes()
            self.assertFalse(raw_out.startswith(b'\xef\xbb\xbf'))
            self.assertNotIn(b'\r\n', raw_out)
            out_map = dict(line.split('\t', 1) for line in raw_out.decode('utf-8').splitlines())
            self.assertEqual(codec.decode_line(out_map['00000001']), edited_text)
            self.assertEqual(codec.decode_line(out_map['00000002']), 'خط دوم')

    def test_four_column_decode_and_encode(self) -> None:
        with tempfile.TemporaryDirectory() as tmpdir:
            tmp = pathlib.Path(tmpdir)
            raw_tsv = tmp / 'subtitles.tsv'
            raw_tsv.write_text(f"0000000a\t{codec.encode_line('سلام جهان')}\n", encoding='utf-8')
            en_fa = tmp / 'en_fa.tsv'
            en_fa.write_text(
                'hash\tcategory\tenglish\tpersian\n'
                '0000000a\tdialogue\tHello world\tplaceholder\n',
                encoding='utf-8',
            )
            paired = tmp / 'paired.tsv'
            with contextlib.redirect_stdout(io.StringIO()):
                self.assertEqual(
                    codec.cmd_decode(argparse.Namespace(inp=str(raw_tsv), out=str(paired), en_fa=str(en_fa))),
                    0,
                )
            paired_lines = paired.read_text(encoding='utf-8').splitlines()
            self.assertEqual(paired_lines[1], '0000000a\tdialogue\tHello world\tسلام جهان')

            rebuilt = tmp / 'rebuilt.tsv'
            with contextlib.redirect_stdout(io.StringIO()):
                self.assertEqual(
                    codec.cmd_encode(argparse.Namespace(inp=str(paired), out=str(rebuilt), base_zip=None, out_zip=None)),
                    0,
                )
            self.assertEqual(rebuilt.read_text(encoding='utf-8'), raw_tsv.read_text(encoding='utf-8'))

    def test_out_zip_format_and_cli_errors(self) -> None:
        self.assertEqual(codec.encode_line(''), '')
        self.assertEqual(codec.decode_line(''), '')
        self.assertEqual(codec.encode_line('   '), '   ')
        self.assertEqual(codec.decode_line('   '), '   ')

        with tempfile.TemporaryDirectory() as tmpdir:
            tmp = pathlib.Path(tmpdir)
            edited = tmp / 'edited.tsv'
            edited.write_text('00000001\tآزمایش\n', encoding='utf-8')
            # --out-zip without --base-zip returns exit code 2 cleanly.
            err_buf = io.StringIO()
            with contextlib.redirect_stderr(err_buf):
                rc = codec.cmd_encode(
                    argparse.Namespace(
                        inp=str(edited),
                        out=str(tmp / 'out.tsv'),
                        base_zip=None,
                        out_zip=str(tmp / 'out.zip'),
                    )
                )
            self.assertEqual(rc, 2)
            self.assertIn('--base-zip', err_buf.getvalue())
            base_zip = tmp / 'base.zip'
            with zipfile.ZipFile(base_zip, 'w', compression=zipfile.ZIP_DEFLATED) as zf:
                zf.writestr('subtitles.tsv', f"00000001\t{codec.encode_line('قدیم')}\n".encode('utf-8'))
                zf.writestr('persian_font.gfx', b'GFX')
            out_zip = tmp / 'out.zip'
            with contextlib.redirect_stdout(io.StringIO()):
                self.assertEqual(
                    codec.cmd_encode(
                        argparse.Namespace(
                            inp=str(edited),
                            out=str(tmp / 'out.tsv'),
                            base_zip=str(base_zip),
                            out_zip=str(out_zip),
                        )
                    ),
                    0,
                )
            with zipfile.ZipFile(out_zip) as zout:
                for info in zout.infolist():
                    self.assertEqual(info.compress_type, zipfile.ZIP_DEFLATED)
                    self.assertEqual(info.flag_bits, 0)

    def test_multiword_accented_latin_and_ampersand(self) -> None:
        s1 = 'نام شهر Vice City و عنوان Grand Theft Auto است.'
        e1 = codec.encode_line(s1)
        self.assertIn('Vice City', e1)
        self.assertIn('Grand Theft Auto', e1)
        self.assertEqual(codec.decode_line(e1), s1)

        s2 = 'عبارت «Rock, Paper, Scissors» اینجا هست.'
        e2 = codec.encode_line(s2)
        self.assertIn('Rock, Paper, Scissors', e2)
        self.assertEqual(codec.decode_line(e2), s2)

        s3 = 'شرکت H&L و تیم A&R و شبکه AT&T فعال هستند.'
        e3 = codec.encode_line(s3)
        for token in ('H&L', 'A&R', 'AT&T'):
            self.assertIn(token, e3)
        self.assertEqual(codec.decode_line(e3), s3)

        s4 = '¡Ave María! کلمهٔ bebé و cariño درست بماند.'
        e4 = codec.encode_line(s4)
        for token in ('Ave María', 'bebé', 'cariño'):
            self.assertIn(token, e4)
        self.assertEqual(codec.decode_line(e4), s4)

    def test_encode_base_zip_appends_new_hashes_and_skips_comments(self) -> None:
        base_rows = [('00000001', 'متن اول'), ('00000002', 'متن دوم')]
        base_tsv = '\n'.join(f'{h}\t{codec.encode_line(t)}' for h, t in base_rows) + '\n'
        with tempfile.TemporaryDirectory() as tmpdir:
            tmp = pathlib.Path(tmpdir)
            base_zip = tmp / 'base.zip'
            with zipfile.ZipFile(base_zip, 'w', compression=zipfile.ZIP_DEFLATED) as zf:
                zf.writestr('subtitles.tsv', base_tsv.encode('utf-8'))
                zf.writestr('persian_font.gfx', b'GFX')

            edited_tsv = tmp / 'edited.tsv'
            edited_tsv.write_text(
                '\n'
                '# comment line\n'
                '; semicolon comment\n'
                'hash\ttext\n'
                '00000001\tمتن ویرایش\u200cشده\n'
                '00000004\tسطر جدید\n',
                encoding='utf-8',
            )
            out_tsv = tmp / 'out.tsv'
            out_zip = tmp / 'out.zip'
            err_buf = io.StringIO()
            with contextlib.redirect_stdout(io.StringIO()), contextlib.redirect_stderr(err_buf):
                rc = codec.cmd_encode(
                    argparse.Namespace(
                        inp=str(edited_tsv),
                        out=str(out_tsv),
                        base_zip=str(base_zip),
                        out_zip=str(out_zip),
                    )
                )
            self.assertEqual(rc, 0)
            self.assertEqual(err_buf.getvalue(), '')
            with zipfile.ZipFile(out_zip) as zout:
                rebuilt = [
                    tuple(line.split('\t', 1))
                    for line in zout.read('subtitles.tsv').decode('utf-8').splitlines()
                ]
            self.assertEqual([h for h, _ in rebuilt], ['00000001', '00000002', '00000004'])
            rebuilt_map = dict(rebuilt)
            self.assertEqual(codec.decode_line(rebuilt_map['00000001']), 'متن ویرایش\u200cشده')
            self.assertEqual(codec.decode_line(rebuilt_map['00000002']), 'متن دوم')
            self.assertEqual(codec.decode_line(rebuilt_map['00000004']), 'سطر جدید')


if __name__ == '__main__':
    unittest.main()