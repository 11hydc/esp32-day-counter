#!/usr/bin/env python
# -*- coding: utf-8 -*-
"""一键构建：文本版 SVG → 转曲 SVG → 1:1 PDF → 高清 PNG → AI
用法（在项目根目录）: python tools/build.py
"""
import os, re, subprocess, sys, tempfile, shutil

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
EXP = os.path.join(ROOT, 'export')
SVG_SRC = os.path.join(EXP, 'lc_panel.svg')
SVG_CURVE = os.path.join(EXP, 'lc_panel_curve.svg')
PDF = os.path.join(EXP, '立创面板询价_88x58_1比1.pdf')
AI = os.path.join(EXP, '立创面板_88x58_2款.ai')
PNG = os.path.join(EXP, '立创面板询价_88x58.png')
EDGE = r'C:\Program Files (x86)\Microsoft\Edge\Application\msedge.exe'
PAGE_W, PAGE_H = '246mm', '156mm'

def run(cmd):
    r = subprocess.run(cmd, capture_output=True, text=True)
    if r.returncode != 0:
        print('FAILED:', ' '.join(cmd)[:120]); print(r.stdout[-500:], r.stderr[-500:]); sys.exit(1)

def edge(args):
    prof = tempfile.mkdtemp()
    base = [EDGE, '--headless=new', '--disable-gpu', '--user-data-dir=' + prof]
    run(base + args)
    shutil.rmtree(prof, ignore_errors=True)

def main():
    # 1. 转曲
    run([sys.executable, os.path.join(ROOT, 'tools', 'txt2path.py'), SVG_SRC, SVG_CURVE])

    svg = open(SVG_CURVE, encoding='utf-8').read()
    body = re.sub(r'^<\?xml[^>]*\?>\s*', '', svg)
    body = body.replace('width="%s" height="%s"' % (PAGE_W, PAGE_H), 'width="100%" height="100%"', 1)

    def page_html(shell_css, svg_css):
        return ('<!DOCTYPE html><html lang="zh"><head><meta charset="utf-8">\n<style>\n'
                '  @page { size: %s %s; margin: 0; }\n'
                '  html,body{margin:0;padding:0;background:#fbfbf9;}\n'
                '  #wrap{%s}\n  #wrap svg{%s}\n'
                '</style></head><body><div id="wrap">%s</div></body></html>'
                % (PAGE_W, PAGE_H, shell_css, svg_css, body))

    pdf_html = os.path.join(EXP, '_pdf.html')
    png_html = os.path.join(EXP, '_png.html')
    open(pdf_html, 'w', encoding='utf-8').write(page_html(
        'width:%s;height:%s;overflow:hidden;' % (PAGE_W, PAGE_H),
        'display:block;width:%s;height:%s;' % (PAGE_W, PAGE_H)))
    open(png_html, 'w', encoding='utf-8').write(page_html(
        'width:1476px;height:936px;',
        'display:block;width:100%;height:100%;'))

    # 2. PDF 1:1
    edge(['--no-pdf-header-footer', '--print-to-pdf=' + PDF,
          'file:///' + pdf_html.replace('\\', '/')])
    # 3. PNG 两倍
    edge(['--hide-scrollbars', '--force-device-scale-factor=2', '--window-size=1476,936',
          '--screenshot=' + PNG, 'file:///' + png_html.replace('\\', '/')])

    # 4. AI（PDF 兼容，Illustrator / CorelDRAW 均可打开）
    import pymupdf
    doc = pymupdf.open(PDF)
    doc.set_metadata({
        'title': '亚克力面板 88x58 2款各1片 1:1',
        'author': 'Han',
        'subject': '立创面板定制 · 黑色半透明亚克力 2.8mm · 双面印 + 强遮光',
        'keywords': '面板,亚克力,立创,CMYK 40/40/40/100,1:1,文字已转曲',
        'creator': 'Acrylic Panel Spec',
        'producer': 'Acrylic Panel Spec',
    })
    doc.save(AI, garbage=4, deflate=True, clean=True)
    doc.close()

    # 5. 校验
    d = pymupdf.open(AI)
    pg = d[0]
    print('PDF  %.2f x %.2f mm' % (pg.rect.width / 72 * 25.4, pg.rect.height / 72 * 25.4))
    print('页数 %d | 字体 %d | 可提取文字 %d | 矢量对象 %d'
          % (d.page_count, len(pg.get_fonts()), len(pg.get_text().strip()), len(pg.get_drawings())))
    for f in (SVG_CURVE, PDF, AI, PNG):
        print('  %-52s %7.1f KB' % (os.path.basename(f), os.path.getsize(f) / 1024))

if __name__ == '__main__':
    main()
