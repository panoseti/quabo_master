"""FW_VERSION of the Quabo firmware, from the git tag.

Tags are vA.B with B even (0..8). The QFP board (PCB_REV 0) uses A.B, the BGA board
(PCB_REV 1) A.(B+1), written as the digits of A and B padded to 4, as in the released images:
v21.4 -> QFP "0214", BGA "0215"; v21.6 -> "0216", "0217".
Only a tag on the commit itself counts. Without one (test builds) the version is "0000",
also when an older commit has a tag.
"""

from fpgabuild import ext

TEST_VERSION = "0000"


@ext
def fw_version(ctx):
    try:
        tag = ctx.git.describe(tags=True, abbrev=0)  # nearest tag
        exact = ctx.git.describe(tags=True)          # <tag>-<n>-g<hash> unless HEAD is tagged
    except Exception:
        return TEST_VERSION
    if not tag or exact != tag:
        return TEST_VERSION
    if not tag.startswith("v") or "." not in tag:
        return TEST_VERSION
    major, minor = (int(x) for x in tag[1:].split(".")[:2])
    if minor % 2 or not 0 <= minor <= 8:
        raise ctx.error(f"tag {tag}: the minor number must be even, 0 to 8 (the BGA board adds 1)")
    minor += int(ctx.vars["PCB_REV"])
    if not 0 <= major <= 99:
        raise ctx.error(f"tag {tag}: the major number must be 0 to 99")
    return f"{major * 10 + minor:04d}"
