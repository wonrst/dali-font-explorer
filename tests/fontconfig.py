# SPDX-FileCopyrightText: 2026 Bowon Ryu
# SPDX-License-Identifier: Apache-2.0

"""Compare library output with independently parsed CLI requests on this host."""
import subprocess
import sys


def run(*argv):
    return subprocess.check_output(argv).splitlines()


def compare(pattern, family, lang, text=""):
    for mode in ("best", "-s", "-a"):
        app = run(test, family, lang, mode, text)
        opts = [] if mode == "best" else [mode]
        cli = run("fc-match", *opts, "-f", "%{file}|%{index}\n", pattern)
        if app != cli:
            raise AssertionError((pattern, mode, len(app), len(cli), app[:2], cli[:2]))
    return 3


test = sys.argv[1]
installed = run("fc-match", "-f", "%{family[0]}")[0].decode()
defaults = ":weight=80:width=100:slant=0:pixelsize=32"
count = compare("", "", "", "@default")
for family in dict.fromkeys(["", "sans-serif", "monospace", "missing-XYZ-example", installed]):
    for lang in ["", "ko", "ko-KR", "ko-kr", "ko_KR", "ko_kr", "ja-JP", "zh-CN", "zh-TW", "zh-HK", "en-US", "ar-SA"]:
        pattern = family.replace("-", r"\-") + defaults
        if lang:
            pattern += ":lang=" + lang
        count += compare(pattern, family, lang)
for text in ["骨", "A한骨😀", "👩‍💻", "\U0010ffff"]:
    charset = " ".join(f"{ord(c):x}" for c in text)
    count += compare(defaults + ":lang=ko-KR:charset=" + charset, "", "ko-KR", text)
print(count, "matching best, trimmed and untrimmed results")
