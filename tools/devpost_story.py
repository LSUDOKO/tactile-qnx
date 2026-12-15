#!/usr/bin/env python3
"""Build docs/devpost-story.md: the Devpost "About the project" text.

It is the Devpost story sections from docs/devpost.md followed by the whole
README, rewritten so it renders on Devpost:
  - images point at the copies the website serves (site/build.sh copies docs/img
    and the lab evidence images there),
  - Mermaid diagrams become the PNGs in docs/img/diagrams/ (rendered from the
    same blocks; re-render them when a diagram changes),
  - relative links point at the files on GitHub,
  - the README's HTML header, <details> and <br/> become plain Markdown.

    python3 tools/devpost_story.py
"""
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SITE = "https://tactile-qnx.adoranto737.workers.dev"
REPO = "https://github.com/LSUDOKO/tactile-qnx"
OUT = ROOT / "docs" / "devpost-story.md"
SKIP = ("Features in depth", "Testing", "Run in QEMU", "Research behind", "Complete repository tree",
        "Submission checklist", "Troubleshooting", "Build", "Repository layout", "Wire formats",
        "Judging criteria", "Threading", "Security model")


def asset_url(path: str) -> str:
    path = path.lstrip("./")
    if path == "docs/video/tactile-demo.mp4":
        return f"{SITE}/video/tactile-demo.mp4"
    if re.search(r"\.(png|gif|jpe?g|svg|webp)$", path, re.I):
        return f"{SITE}/{path}"
    if path.endswith("/"):
        return f"{REPO}/tree/main/{path}"
    return f"{REPO}/blob/main/{path}"


def is_relative(u: str) -> bool:
    return not re.match(r"^(https?:|mailto:|#)", u)


def rewrite(md: str) -> str:
    # Mermaid blocks -> rendered diagrams, in order.
    n = 0

    def mermaid(_m):
        nonlocal n
        n += 1
        p = f"docs/img/diagrams/diagram-{n}.png"
        assert (ROOT / p).exists(), f"missing {p}: render the Mermaid block"
        return f"![Diagram {n}]({SITE}/{p})\n"

    md = re.sub(r"```mermaid\n.*?```\n?", mermaid, md, flags=re.S)
    # <img src="x" alt="y"> -> ![y](url)
    def img(m):
        tag = m.group(0)
        src = re.search(r'src="([^"]+)"', tag).group(1)
        alt = (re.search(r'alt="([^"]*)"', tag) or [None, ""])[1]
        return f"![{alt}]({asset_url(src) if is_relative(src) else src})"

    md = re.sub(r"<img [^>]*>", img, md)
    md = re.sub(r"<summary>(.*?)</summary>", r"**\1**\n", md, flags=re.S)
    md = re.sub(r"</?(details|p|picture|source)[^>]*>", "", md)
    md = md.replace("<br/>", "  \n")
    # Markdown links and images with relative targets.
    md = re.sub(r"\]\(([^)\s]+)\)",
                lambda m: f"]({asset_url(m.group(1)) if is_relative(m.group(1)) else m.group(1)})", md)
    # <a href="relative"> -> absolute
    md = re.sub(r'href="([^"]+)"', lambda m: f'href="{asset_url(m.group(1)) if is_relative(m.group(1)) else m.group(1)}"', md)
    return md


def main():
    readme = (ROOT / "README.md").read_text()
    devpost = (ROOT / "docs" / "devpost.md").read_text()
    story = devpost[devpost.index("## Inspiration"):]
    body = readme[readme.index("## About"):]
    # Devpost caps the story at 50,000 characters: leave out the longest
    # reference sections and link to them on GitHub instead.
    kept, skipped = [], []
    for sec in re.split(r"(?m)^(?=## )", body):
        title = sec.split("\n", 1)[0][3:].strip()
        (skipped if any(title.startswith(t) for t in SKIP) else kept).append((title, sec))
    body = "".join(sec for _, sec in kept)
    body += "\n## More in the README\n\nThese sections are on GitHub, left out here for length:\n\n" + "".join(
        f"- [{t}]({REPO}#{re.sub(r'[^a-z0-9 -]', '', t.lower()).replace(' ', '-')})\n" for t, _ in skipped)
    head = f"""![Tactile: a virtio multitouch driver for QNX 8.0]({SITE}/docs/img/banner.png)

# Tactile: a virtio multitouch driver for QNX 8.0

Ten real fingers for a QNX guest in a virtual machine, through QNX's own touch stack,
and a regression lab that turns those VMs into a CI gate for touch UIs.

**Code (open source, Apache-2.0):** {REPO}
**Website:** {SITE}
**Video (YouTube):** https://youtu.be/oLbOIdEedxE
**Evidence logs from QNX 8.0:** {REPO}/tree/main/docs/evidence
**Codelab:** {REPO}/blob/main/docs/codelab.md

"""
    built = "\n---\n\n# The full project documentation\n\nBelow is the project README, with its pictures and diagrams; a few long reference sections are linked at the end.\n\n"
    text = rewrite(head + story + built + body)
    assert len(text) <= 50000, f"{len(text)} characters: Devpost allows 50,000"
    OUT.write_text(text)
    print(f"wrote {OUT.relative_to(ROOT)} ({len(OUT.read_text())} chars)")


if __name__ == "__main__":
    main()
