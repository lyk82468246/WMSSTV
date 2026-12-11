#!/usr/bin/env python3
"""
scripts/audit_repo.py -- Static repository guardrail for WMSSTV (AGENTS.md contract)

Checks:
  1. VS2008 .sln/.vcproj files are ASCII-only, CRLF-only (no bare LF).
  2. Zero static aygshell.lib or imaging.lib in any .vcproj.
  3. All ARMV4I configs explicitly pass /SUBSYSTEM:WINDOWSCE,5.00.
  4. i18n catalogs (en-US.lang, zh-CN.lang) match i18n_keys.h 100% and have
     identical printf format specifier sequences on every key.
  5. Strict VC++ 9.0 C++98 hygiene across WMSSTV core modules (no C++11 headers/tokens).
"""

import glob
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ERRORS = []


def fail(msg):
    ERRORS.append(msg)
    print("[AUDIT FAIL] " + msg)


def check_vs2008_files():
    paths = sorted(glob.glob(os.path.join(ROOT, "build", "vs2008", "*.sln")) +
                   glob.glob(os.path.join(ROOT, "build", "vs2008", "*.vcproj")))
    for p in paths:
        rel = os.path.relpath(p, ROOT)
        raw = open(p, "rb").read()
        if any(b >= 128 for b in raw):
            fail("%s contains non-ASCII bytes" % rel)
        if b"\n" in raw.replace(b"\r\n", b""):
            fail("%s contains bare LF (must be CRLF)" % rel)
        txt = raw.decode("ascii", errors="ignore")
        if p.endswith(".vcproj"):
            low = txt.lower()
            if "aygshell.lib" in low or "imaging.lib" in low:
                fail("%s statically links forbidden aygshell.lib/imaging.lib" % rel)
            if "armv4i" in low and "/subsystem:windowsce,5.00" not in low:
                fail("%s ARMV4I config missing /subsystem:windowsce,5.00" % rel)
            if "subsystem:windowsce,5.02" in low:
                fail("%s uses forbidden subsystem:windowsce,5.02" % rel)
    print("[AUDIT OK] VS2008 .sln/.vcproj encoding, CRLF, subsystem & forbidden-lib checks (%d files)" % len(paths))


def parse_lang_file(path):
    res = {}
    sec = ""
    with open(path, "r", encoding="utf-8-sig") as f:
        for line in f:
            s = line.strip()
            if not s or s.startswith("#") or s.startswith(";"):
                continue
            if s.startswith("[") and s.endswith("]"):
                sec = s[1:-1].lower()
            elif sec == "strings" and "=" in s:
                k, v = s.split("=", 1)
                res[k.strip()] = v.lstrip(" \t")
    return res


def extract_fmt_specs(s):
    return [m.group(0) for m in re.finditer(r"%(?:%|[0-9.\-+]*[hlL]*[diuoxXfFeEgGcs])", s) if m.group(0) != "%%"]


def check_i18n():
    keys_h = os.path.join(ROOT, "src", "common", "i18n_keys.h")
    keys_code = re.sub(r"/\*.*?\*/", "", open(keys_h, "r", encoding="utf-8").read(), flags=re.S)
    keys = re.findall(r'WMSSTV_STR\([^,]+,\s*"([^"]+)"', keys_code)
    en = parse_lang_file(os.path.join(ROOT, "resources", "lang", "en-US.lang"))
    zh = parse_lang_file(os.path.join(ROOT, "resources", "lang", "zh-CN.lang"))
    for name, cat in [("en-US.lang", en), ("zh-CN.lang", zh)]:
        missing = [k for k in keys if k not in cat]
        extra = [k for k in cat if k not in keys]
        if missing:
            fail("%s missing %d keys: %s" % (name, len(missing), ", ".join(missing[:5])))
        if extra:
            fail("%s has %d unknown keys: %s" % (name, len(extra), ", ".join(extra[:5])))
    for k in keys:
        if k in en and k in zh:
            fe, fz = extract_fmt_specs(en[k]), extract_fmt_specs(zh[k])
            if fe != fz:
                fail("i18n format mismatch on key '%s': en=%s zh=%s" % (k, fe, fz))
    print("[AUDIT OK] i18n catalogs (%d keys, 100%% parity & printf specifier match)" % len(keys))


def check_cpp98_redlines():
    patterns = [
        os.path.join(ROOT, "src", "common", "*.*"),
        os.path.join(ROOT, "src", "platform", "*.*"),
        os.path.join(ROOT, "src", "dsp_hal", "*.*"),
        os.path.join(ROOT, "src", "modems", "sstv", "*.*"),
        os.path.join(ROOT, "src", "audio", "audio_engine.*"),
        os.path.join(ROOT, "src", "audio", "spsc_ringbuf.h"),
        os.path.join(ROOT, "src", "ui", "sstv_*.*"),
        os.path.join(ROOT, "src", "ui", "dsp_dialog.*"),
        os.path.join(ROOT, "src", "ui", "file_picker.*"),
    ]
    forbidden = [
        (r"#\s*include\s*<(?:cstdint|thread|atomic|chrono|array)>", "C++11 header"),
        (r"\bnullptr\b", "C++11 nullptr"),
        (r"\benum\s+class\b", "C++11 enum class"),
    ]
    checked = 0
    for pat in patterns:
        for p in sorted(glob.glob(pat)):
            checked += 1
            txt = open(p, "r", encoding="utf-8", errors="ignore").read()
            # Strip /* ... */ comments before checking tokens
            code = re.sub(r"/\*.*?\*/", "", txt, flags=re.S)
            for rx, label in forbidden:
                if re.search(rx, code):
                    fail("%s uses forbidden %s" % (os.path.relpath(p, ROOT), label))
    print("[AUDIT OK] VC++ 9.0 C++98 hygiene across %d core files" % checked)


def check_docs():
    doc_paths = [
        os.path.join(ROOT, "README.md"),
        os.path.join(ROOT, "README.en.md"),
        os.path.join(ROOT, "AGENTS.md"),
        os.path.join(ROOT, "THIRD_PARTY_NOTICES.md"),
    ] + sorted(glob.glob(os.path.join(ROOT, "docs", "*.md")))
    link_count = 0
    for p in doc_paths:
        if not os.path.isfile(p):
            continue
        rel = os.path.relpath(p, ROOT)
        try:
            txt = open(p, "r", encoding="utf-8").read()
        except UnicodeDecodeError as ex:
            fail("%s is not valid UTF-8: %s" % (rel, ex))
            continue
        # Strip fenced code blocks before checking markdown links
        stripped = re.sub(r"```.*?```", "", txt, flags=re.S)
        for m in re.finditer(r"\[[^\]]+\]\(([^)]+)\)", stripped):
            target = m.group(1).strip()
            if not target or target.startswith(("#", "http://", "https://", "mailto:")):
                continue
            target_path = target.split("#", 1)[0]
            if not target_path:
                continue
            resolved = os.path.normpath(os.path.join(os.path.dirname(p), target_path))
            link_count += 1
            if not os.path.exists(resolved):
                fail("%s has broken relative link: %s" % (rel, target))
    print("[AUDIT OK] Docs UTF-8 & relative links (%d files, %d links)" % (len(doc_paths), link_count))


if __name__ == "__main__":
    check_vs2008_files()
    check_i18n()
    check_cpp98_redlines()
    check_docs()
    if ERRORS:
        print("\nAUDIT FAILED (%d issue(s))" % len(ERRORS))
        sys.exit(1)
    print("\n=== ALL WMSSTV REPO AUDITS PASSED ===")
    sys.exit(0)
