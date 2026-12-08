"""FW_VERSION of the Quabo firmware, from the git tag.

Tags are vA.B with B even. The QFP board (PCB_REV 0) uses A.B, the BGA board (PCB_REV 1)
A.(B+1), written as 4 digits: v21.4 -> QFP "2104", BGA "2105".
Without a tag on the commit (development builds) the version is "xxxx", as the original
create_binfile.tcl used when no version was typed in.
"""

from fpgabuild import ext


@ext
def fw_version(ctx):
    try:
        tag = ctx.git.describe(tags=True, abbrev=0)
    except Exception:
        return "xxxx"
    if not tag or not tag.startswith("v") or "." not in tag:
        return "xxxx"
    major, minor = (int(x) for x in tag[1:].split(".")[:2])
    if minor % 2:
        raise ctx.error(f"tag {tag}: the minor number must be even (the BGA board adds 1)")
    minor += int(ctx.vars["PCB_REV"])
    return f"{major:02d}{minor:02d}"
