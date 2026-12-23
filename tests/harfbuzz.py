# SPDX-FileCopyrightText: 2026 Bowon Ryu
# SPDX-License-Identifier: Apache-2.0

import subprocess
import sys
import json
import os

test, hb = sys.argv[1:]
env = os.environ.copy()
if os.getenv("HB_CLI_LIB"):
    env["LD_LIBRARY_PATH"] = os.getenv("HB_CLI_LIB")
for text, lang, script, direction, features in [
    ("office AV", "en", "Latn", "ltr", ""),
    ("office AV", "en", "Latn", "ltr", "liga=0,kern=0"),
    ("éā", "en", "Latn", "ltr", ""),
    ("مرحبا", "ar", "Arab", "rtl", ""),
    ("שלום", "he", "Hebr", "rtl", ""),
    ("骨直令", "ja", "Hani", "ltr", ""),
    ("骨直令", "zh-CN", "Hani", "ltr", "locl=0"),
    ("👩‍💻", "en", "Zyyy", "ltr", ""),
    ("❤️", "en", "Zyyy", "ltr", ""),
    ("❤︎", "en", "Zyyy", "ltr", ""),
    ("👍🏽", "en", "Zyyy", "ltr", ""),
    ("🇰🇷", "en", "Zyyy", "ltr", ""),
    ("1️⃣", "en", "Zyyy", "ltr", ""),
    ("🧑‍🚒", "en", "Zyyy", "ltr", ""),
    ("\U0001faeb", "en", "Zyyy", "ltr", ""),
    ("\U0010FFFF", "en", "Latn", "ltr", ""),
]:
    cp = "1f469" if script=="Zyyy" else f"{ord(text[0]):x}"
    path, index = subprocess.check_output(
        ["fc-match", "-f", "%{file}|%{index}", f":lang={lang}:charset={cp}"],
        text=True).rsplit("|",1)
    result = subprocess.check_output([test,path,index,lang,script,direction,features,text],text=True).splitlines()
    size = int(result[0])
    cli = subprocess.check_output([
        hb, "--no-glyph-names", "--utf8-clusters", "--output-format=json",
        "--font-funcs=ft", "--ft-load-flags=1048578", f"--font-size={size*64}",
        f"--face-index={index}", f"--language={lang}", f"--script={script}",
        f"--direction={direction}",f"--features={features}",path,text],env=env)
    expected = [[g[k] for k in ("g","cl","ax","ay","dx","dy")] for g in json.loads(cli)]
    actual = [list(map(int,line.split())) for line in result[1:]]
    print(path,index,text,features,actual)
    if actual!=expected:
        raise AssertionError(expected)
