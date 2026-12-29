#!/usr/bin/env python3
"""Generate resources/icons/*.svg and resources/linscp.qrc.

Line icons use a 24x24 grid with round strokes (same style as the HTML mockup).
Each line icon is also emitted as "<name>-light" for dark backgrounds (terminal header,
coloured buttons). Run from the project root:  python tools/gen_icons.py
"""
import os

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, "resources", "icons")

DARK = "#3d3d3d"
LIGHT = "#e8e8e8"

LINE = {
    "back": '<path d="M15 5l-7 7 7 7"/>',
    "forward": '<path d="M9 5l7 7-7 7"/>',
    "up": '<path d="M12 19V5M5 12l7-7 7 7"/>',
    "home": '<path d="M3 11l9-7 9 7M5 10v10h5v-6h4v6h5V10"/>',
    "refresh": '<path d="M20 12a8 8 0 1 1-2.34-5.66M20 4v5h-5"/>',
    "bookmark": '<path d="M6 3h12v18l-6-4-6 4z"/>',
    "search": '<circle cx="11" cy="11" r="7"/><path d="M20 20l-4-4"/>',
    "folder": '<path d="M3 6h6l2 2h10v11H3z"/>',
    "folder-plus": '<path d="M3 6h6l2 2h10v11H3z"/><path d="M12 11v6M9 14h6"/>',
    "file-plus": '<path d="M6 3h8l5 5v13H6z"/><path d="M14 3v5h5M12.5 12v6M9.5 15h6"/>',
    "edit": '<path d="M4 20h4L19 9l-4-4L4 16z"/><path d="M13 7l4 4"/>',
    "rename": '<rect x="3" y="8" width="12" height="8" rx="1"/><path d="M18 5v14M16 5h4M16 19h4"/>',
    "trash": '<path d="M4 7h16M9 7V4h6v3M6 7l1 13h10l1-13M10 11v6M14 11v6"/>',
    "delete": '<path d="M6 6l12 12M18 6L6 18"/>',
    "info": '<circle cx="12" cy="12" r="9"/><path d="M12 11v6M12 7.5v.5"/>',
    "view-details": '<path d="M4 6h16M4 10h16M4 14h16M4 18h16"/>',
    "view-list": '<path d="M4 6h2M9 6h11M4 12h2M9 12h11M4 18h2M9 18h11"/>',
    "view-small": '<rect x="4" y="4" width="4" height="4"/><rect x="10" y="4" width="4" height="4"/>'
                  '<rect x="16" y="4" width="4" height="4"/><rect x="4" y="10" width="4" height="4"/>'
                  '<rect x="10" y="10" width="4" height="4"/><rect x="16" y="10" width="4" height="4"/>'
                  '<rect x="4" y="16" width="4" height="4"/><rect x="10" y="16" width="4" height="4"/>'
                  '<rect x="16" y="16" width="4" height="4"/>',
    "view-large": '<rect x="4" y="4" width="7" height="7" rx="1"/><rect x="13" y="4" width="7" height="7" rx="1"/>'
                  '<rect x="4" y="13" width="7" height="7" rx="1"/><rect x="13" y="13" width="7" height="7" rx="1"/>',
    "view-preview": '<rect x="3" y="4" width="18" height="16" rx="1"/><path d="M14 4v16M16.5 8h2M16.5 11h2"/>',
    "tree": '<path d="M6 3v15h5M6 8h5"/><rect x="11" y="5" width="9" height="6" rx="1"/><rect x="11" y="15" width="9" height="6" rx="1"/>',
    "eye": '<path d="M2 12s4-7 10-7 10 7 10 7-4 7-10 7S2 12 2 12z"/><circle cx="12" cy="12" r="3"/>',
    "select": '<rect x="4" y="4" width="16" height="16" rx="2"/><path d="M8 12l3 3 5-6"/>',
    "select-all": '<rect x="3" y="3" width="13" height="13" rx="2"/><path d="M20 8v11a1 1 0 0 1-1 1H8"/><path d="M6.5 9.5l2.5 2.5 4-5"/>',
    "invert": '<circle cx="12" cy="12" r="9"/><path d="M12 3a9 9 0 0 1 0 18z" fill="{c}"/>',
    "deselect": '<rect x="4" y="4" width="16" height="16" rx="2" stroke-dasharray="3 2.5"/><path d="M9 9l6 6M15 9l-6 6"/>',
    "upload": '<path d="M12 16V4M7 9l5-5 5 5M4 20h16"/>',
    "download": '<path d="M12 4v12M7 11l5 5 5-5M4 20h16"/>',
    "open": '<path d="M3 19V6h6l2 2h8v3"/><path d="M3 19l3-8h16l-3 8z"/>',
    "copy": '<rect x="8" y="8" width="12" height="12" rx="2"/><path d="M16 8V5a1 1 0 0 0-1-1H5a1 1 0 0 0-1 1v10a1 1 0 0 0 1 1h3"/>',
    "paste": '<rect x="5" y="5" width="14" height="16" rx="2"/><rect x="9" y="3" width="6" height="4" rx="1"/>',
    "terminal": '<rect x="3" y="4" width="18" height="16" rx="2"/><path d="M7 9l3 3-3 3M12 15h5"/>',
    "computer": '<rect x="3" y="4" width="18" height="12" rx="1"/><path d="M8 20h8M12 16v4"/>',
    "server": '<rect x="4" y="4" width="16" height="7" rx="1"/><rect x="4" y="13" width="16" height="7" rx="1"/>'
              '<path d="M8 7.5h.01M8 16.5h.01M12 7.5h4M12 16.5h4"/>',
    "clear": '<path d="M4 20h16M7 16l8-12 4 2.6-8 12z"/>',
    "chevron-down": '<path d="M6 9l6 6 6-6"/>',
    "chevron-up": '<path d="M6 15l6-6 6 6"/>',
    "help": '<circle cx="12" cy="12" r="9"/><path d="M9.5 9a2.5 2.5 0 1 1 3.5 2.3c-.7.3-1 .9-1 1.7v.5M12 17v.5"/>',
    "key": '<circle cx="8" cy="15" r="4"/><path d="M11 12l9-9M16 7l3 3"/>',
    "pause": '<path d="M9 5v14M15 5v14"/>',
    "play": '<path d="M7 4l13 8-13 8z"/>',
    "plug": '<path d="M9 3v5M15 3v5M6 8h12v3a6 6 0 0 1-12 0zM12 17v4"/>',
    "plus": '<path d="M12 5v14M5 12h14"/>',
    "queue": '<path d="M4 6h12M4 12h12M4 18h8M18 14v7M15 18l3 3 3-3"/>',
    "settings": '<circle cx="12" cy="12" r="3"/><circle cx="12" cy="12" r="7"/>'
                '<path d="M12 2v3M12 19v3M2 12h3M19 12h3M4.9 4.9L7 7M17 17l2.1 2.1M4.9 19.1L7 17M17 7l2.1-2.1"/>',
    "lock": '<rect x="5" y="11" width="14" height="10" rx="2"/><path d="M8 11V7a4 4 0 0 1 8 0v4"/>',
}

FOLDER_BACK = '<path d="M2 5.5A1.5 1.5 0 0 1 3.5 4h5.6l2 2h9.4A1.5 1.5 0 0 1 22 7.5V18.5A1.5 1.5 0 0 1 20.5 20h-17A1.5 1.5 0 0 1 2 18.5z" fill="#e5a50a"/>'
FOLDER_FRONT = '<path d="M2 9.5A1.5 1.5 0 0 1 3.5 8h17A1.5 1.5 0 0 1 22 9.5v9A1.5 1.5 0 0 1 20.5 20h-17A1.5 1.5 0 0 1 2 18.5z" fill="#f8c94f"/>'
PAGE = ('<path d="M5.5 2.5h9l4.5 4.5v14a.5.5 0 0 1-.5.5h-13a.5.5 0 0 1-.5-.5v-18a.5.5 0 0 1 .5-.5z" fill="#ffffff" stroke="#9a9996" stroke-width="1"/>'
        '<path d="M14.5 2.5V7H19" fill="#e8e8e7" stroke="#9a9996" stroke-width="1" stroke-linejoin="round"/>')


def badge(color, inner=""):
    return PAGE + f'<rect x="3" y="12" width="13" height="7" rx="1.2" fill="{color}"/>' + inner


COLOR = {
    "folder": FOLDER_BACK + FOLDER_FRONT,
    "folder-color": FOLDER_BACK + FOLDER_FRONT,
    "folder-link": FOLDER_BACK + FOLDER_FRONT +
        '<path d="M9 17.5c0-3 2-4.5 5-4.5h2M14.5 11l2 2-2 2" fill="none" stroke="#7a5400" stroke-width="1.6" stroke-linecap="round" stroke-linejoin="round"/>',
    "folder-up": FOLDER_BACK + FOLDER_FRONT +
        '<path d="M12 18v-7M9 13.5l3-3 3 3" fill="none" stroke="#7a5400" stroke-width="1.8" stroke-linecap="round" stroke-linejoin="round"/>',
    "file": PAGE,
    "file-text": PAGE + '<path d="M8 10h8M8 13h8M8 16h8M8 19h5" stroke="#9a9996" stroke-width="1.2" stroke-linecap="round"/>',
    "file-image": PAGE + '<rect x="6.5" y="10" width="10" height="9" rx="1" fill="#62a0ea"/>'
                         '<path d="M6.5 19l3.5-4 2.5 2.5 1.5-1.5 2.5 3z" fill="#26a269"/><circle cx="14" cy="12.5" r="1.2" fill="#f6d32d"/>',
    "file-archive": PAGE + '<rect x="9.5" y="2.5" width="3" height="16" fill="#986a44"/>'
                           '<path d="M9.5 5h3M9.5 8h3M9.5 11h3M9.5 14h3" stroke="#f6f5f4" stroke-width="1"/>'
                           '<rect x="9" y="16" width="4" height="4" rx=".8" fill="#63452c"/>',
    "file-code": PAGE + '<path d="M9 11l-3 3 3 3M14 11l3 3-3 3" fill="none" stroke="#1c71d8" stroke-width="1.6" stroke-linecap="round" stroke-linejoin="round"/>',
    "file-config": PAGE + '<circle cx="11.5" cy="15" r="3.2" fill="none" stroke="#77767b" stroke-width="1.6"/>'
                          '<path d="M11.5 10v1.5M11.5 18.5V20M6.5 15H8M15 15h1.5M8 11.5l1 1M14 17.5l1 1M8 18.5l1-1M14 12.5l1-1" stroke="#77767b" stroke-width="1.4" stroke-linecap="round"/>',
    "file-pdf": badge("#e01b24", '<text x="9.5" y="17.6" font-family="sans-serif" font-size="5" font-weight="bold" fill="#fff" text-anchor="middle">PDF</text>'),
    "file-media": PAGE + '<circle cx="11.5" cy="15" r="4.5" fill="#9141ac"/><path d="M10.3 12.8v4.4l3.6-2.2z" fill="#fff"/>',
    "file-exec": PAGE + '<rect x="6" y="10" width="11" height="9" rx="1.2" fill="#241f31"/>'
                        '<path d="M8 13l2 1.5-2 1.5M11 17h3" fill="none" stroke="#8ff0a4" stroke-width="1.2" stroke-linecap="round"/>',
    "app": '<defs><linearGradient id="g" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#4a9af0"/><stop offset="1" stop-color="#1a5fb4"/></linearGradient></defs>'
           '<rect x="1.5" y="1.5" width="21" height="21" rx="5" fill="url(#g)"/>'
           '<path d="M6 9h10M13 6l3 3-3 3" fill="none" stroke="#fff" stroke-width="2" stroke-linecap="round" stroke-linejoin="round"/>'
           '<path d="M18 15H8M11 12l-3 3 3 3" fill="none" stroke="#c0f0d0" stroke-width="2" stroke-linecap="round" stroke-linejoin="round"/>',
}


def line_svg(body, color):
    body = body.replace("{c}", color)
    return ('<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" fill="none" '
            f'stroke="{color}" stroke-width="1.8" stroke-linecap="round" stroke-linejoin="round">{body}</svg>\n')


def color_svg(body):
    return f'<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24">{body}</svg>\n'


def main():
    os.makedirs(OUT, exist_ok=True)
    files = {}
    for name, body in LINE.items():
        if name not in COLOR:
            files[name] = line_svg(body, DARK)
        files[name + "-light"] = line_svg(body, LIGHT)
    for name, body in COLOR.items():
        files[name] = color_svg(body)
    for name, svg in files.items():
        with open(os.path.join(OUT, name + ".svg"), "w", encoding="utf-8", newline="\n") as f:
            f.write(svg)
    qrc = ['<!DOCTYPE RCC><RCC version="1.0">', '<qresource prefix="/">']
    qrc += [f'    <file>icons/{n}.svg</file>' for n in sorted(files)]
    qrc += ['</qresource>', '</RCC>', '']
    with open(os.path.join(ROOT, "resources", "linscp.qrc"), "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(qrc))
    print(f"{len(files)} icons written")


if __name__ == "__main__":
    main()
