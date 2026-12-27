#!/usr/bin/env python3
"""The pages that the Vita serves over Wi-Fi, into src/screens/wifi_page.h: tools/wifi_page.html (Wi-Fi Transfer) and
tools/drive_page.html (Google Drive's key), each with tools/page.css in it. Run it after changing one of them:
python3 tools/embed-wifi-page.py   (with --check: is that done? with a page's name: that page, finished, to look at)"""
import pathlib, re, sys
root = pathlib.Path(__file__).resolve().parent.parent
PAGES = {'WF_PAGE': 'wifi_page.html', 'WF_KEY_PAGE': 'drive_page.html'}


def finished(name):
    html = (root / 'tools' / name).read_text(encoding='utf-8')
    css = re.sub(r'/\*.*?\*/\n', '', (root / 'tools' / 'page.css').read_text(encoding='utf-8'), count=1)
    assert html.count('/*page.css*/\n') == 1, name
    return re.sub(r'\n\s*', '\n', html.replace('/*page.css*/\n', css)).strip()  # (indentation dropped: fewer bytes on the wire)


def header():
    lines = ['// Made by tools/embed-wifi-page.py from tools/wifi_page.html, drive_page.html and page.css: change those, then run it.']
    for const, name in PAGES.items():
        lines.append(f'static const char {const}[] =')
        for line in finished(name).split('\n'):
            esc = line.replace('\\', '\\\\').replace('"', '\\"').replace('??', '?\\?')
            lines.append(f'  "{esc}\\n"')
        lines[-1] += ';'
    return '\n'.join(lines) + '\n'


to = root / 'src' / 'screens' / 'wifi_page.h'
if len(sys.argv) > 1 and sys.argv[1] == '--check':
    if to.read_text(encoding='utf-8') != header():
        sys.exit('src/screens/wifi_page.h is not what tools/ says: run python3 tools/embed-wifi-page.py')
elif len(sys.argv) > 1:
    sys.stdout.reconfigure(encoding='utf-8')
    print(finished(sys.argv[1]))
else:
    to.write_text(header(), encoding='utf-8')
    for const, name in PAGES.items():
        print(name, len(finished(name).encode()), 'bytes')
