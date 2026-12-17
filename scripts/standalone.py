"""Package the static demo as one local HTML file after a browser-mode Vite build."""
from pathlib import Path
import re

root = Path(__file__).resolve().parents[1]
dist = root / "frontend/dist"
html = (dist / "index.html").read_text()


def inline_script(match):
    code = (dist / match[1]).read_text().replace("</script", r"<\/script")
    return '<script type="module">' + code + '</script>'


def inline_style(match):
    return '<style>' + (dist / match[1]).read_text() + '</style>'


html, scripts = re.subn(r'<script[^>]*src="([^"]+)"[^>]*></script>', inline_script, html)
html, styles = re.subn(r'<link[^>]*rel="stylesheet"[^>]*href="([^"]+)"[^>]*>', inline_style, html)
if (scripts, styles) != (1, 1):
    raise RuntimeError("Unexpected bundle layout")
licenses = []
for package in ["react", "react-dom", "scheduler", "tailwindcss", "recharts"]:
    directory = root / "frontend/node_modules" / package
    if directory.exists():
        for file in sorted(directory.glob("LICENSE*")):
            if file.is_file():
                licenses.append(package + "\n" + file.read_text())
html += "\n<!-- Third-party licenses\n" + "\n".join(licenses).replace("--", "—") + "\n-->\n"
(root / "docs/cachex-demo.html").write_text(html)
