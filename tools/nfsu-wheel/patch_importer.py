#!/usr/bin/env python3
"""Make NFSU-VR v0.6.0's GameDataImporter also accept one known default.xbe variant.

The three SHA-256 comparisons that can see default.xbe (extractPayload's per-file check,
verifyExecutable and installed) call hashMatches() instead of String.equals. hashMatches()
is exact equality, plus the single pair "expected original xbe" -> "known variant xbe".
Every other file keeps its strict hash check.
"""
import sys

ORIGINAL = "f4b3dc578fa38abb59961c0c1c692f28514b2ca8bfbd43854c726a1636b34b22"
VARIANT = "be08944fffbb83ca83481aa8e6df53f1f4f079c01e40bec2fa52bb3b6e96ea9e"
EQUALS = "Ljava/lang/String;->equals(Ljava/lang/Object;)Z"
HELPER = "Lorg/nfsu1/quest/GameDataImporter;->hashMatches(Ljava/lang/String;Ljava/lang/String;)Z"

path = sys.argv[1]
lines = open(path).read().split("\n")
if any("hashMatches" in l for l in lines):
    sys.exit("already patched")

method = None
patched = []
for i, line in enumerate(lines):
    if line.startswith(".method"):
        method = line
    s = line.strip()
    if not (s.startswith("invoke-virtual {") and s.endswith(EQUALS)):
        continue
    # only comparisons whose second operand was just loaded from Expected.sha256,
    # or hashFile()/hex() results compared against it
    window = "\n".join(lines[max(0, i - 4):i])
    if "GameDataImporter$Expected;->sha256" not in window:
        continue
    regs = s[len("invoke-virtual "):s.index("}") + 1]
    lines[i] = line[:len(line) - len(s)] + f"invoke-static {regs}, {HELPER}"
    patched.append((i + 1, method.split()[-1] if method else "?"))

names = [m for _, m in patched]
expected = ["extractPayload", "verifyExecutable", "installed"]
if len(patched) != 3 or not all(any(n.startswith(e) for n in names) for e in expected):
    sys.exit(f"unexpected comparison sites: {patched}")

lines.append(f"""
# Wheel VR: also accept one known default.xbe variant; every other file stays strict.
.method static hashMatches(Ljava/lang/String;Ljava/lang/String;)Z
    .registers 4

    invoke-virtual {{p0, p1}}, {EQUALS}
    move-result v0
    if-nez v0, :yes

    const-string v1, "{ORIGINAL}"
    invoke-virtual {{v1, p1}}, {EQUALS}
    move-result v0
    if-eqz v0, :no

    const-string v1, "{VARIANT}"
    invoke-virtual {{v1, p0}}, {EQUALS}
    move-result v0
    return v0

    :no
    const/4 v0, 0x0
    return v0

    :yes
    const/4 v0, 0x1
    return v0
.end method
""")
open(path, "w").write("\n".join(lines))
for ln, m in patched:
    print(f"patched line {ln} in {m}")
