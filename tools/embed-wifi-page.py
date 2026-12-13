#!/usr/bin/env python3
"""tools/wifi_page.html -> src/screens/wifi_page.h (the page the Vita serves in Wi-Fi Transfer).
Run it after changing the page: python3 tools/embed-wifi-page.py"""
import pathlib, re
root = pathlib.Path(__file__).resolve().parent.parent
html = (root / 'tools' / 'wifi_page.html').read_text(encoding='utf-8')
html = re.sub(r'\n\s*', '\n', html).strip()  # (indentation dropped: fewer bytes on the wire)
lines = ['// Made by tools/embed-wifi-page.py from tools/wifi_page.html: change that, then run it.',
         'static const char WF_PAGE[] =']
for line in html.split('\n'):
    esc = line.replace('\\', '\\\\').replace('"', '\\"')
    lines.append(f'  "{esc}\\n"')
lines[-1] += ';'
(root / 'src' / 'screens' / 'wifi_page.h').write_text('\n'.join(lines) + '\n', encoding='utf-8')
print(len(html.encode()), 'bytes')
