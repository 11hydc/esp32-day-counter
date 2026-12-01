#!/usr/bin/env python
# -*- coding: utf-8 -*-
"""把 SVG 里的 <text> 全部替换成 <path> 曲线（立创要求：文字必须转曲）。
用法: python txt2path.py in.svg out.svg
字重 / 语言自动选字体：含中日韩字符走微软雅黑，纯拉丁走 Arial。
支持 x / y / font-size / font-weight / letter-spacing / text-anchor / fill / transform(rotate)。
"""
import sys, os
from xml.etree import ElementTree as ET
from fontTools.ttLib import TTFont
from fontTools.pens.svgPathPen import SVGPathPen
from fontTools.pens.transformPen import TransformPen

SVG = 'http://www.w3.org/2000/svg'
ET.register_namespace('', SVG)

F_CJK_R = ('C:/Windows/Fonts/msyh.ttc', 0)
F_CJK_B = ('C:/Windows/Fonts/msyhbd.ttc', 0)
F_LAT_R = ('C:/Windows/Fonts/arial.ttf', None)
F_LAT_B = ('C:/Windows/Fonts/arialbd.ttf', None)

_cache = {}

def load(spec):
    if spec in _cache:
        return _cache[spec]
    path, idx = spec
    font = TTFont(path, fontNumber=idx) if idx is not None else TTFont(path)
    font.upem = font['head'].unitsPerEm
    font.hmtx_t = font['hmtx']
    font.cmapmap = font.getBestCmap()
    font.glyphset = font.getGlyphSet()
    _cache[spec] = font
    return font

def pick(s, bold):
    cjk = any(ord(c) > 0x2E80 for c in s)
    if cjk:
        return load(F_CJK_B if bold else F_CJK_R)
    return load(F_LAT_B if bold else F_LAT_R)

def build(text, font, size, spacing):
    upem = font.upem
    pen = SVGPathPen(font.glyphset)
    x = 0.0
    sp = spacing * upem / size if size else 0.0
    n = 0
    for ch in text:
        if ch in '\n\r':
            continue
        g = font.cmapmap.get(ord(ch))
        if g is not None:
            tp = TransformPen(pen, (1.0, 0.0, 0.0, 1.0, x, 0.0))
            font.glyphset[g].draw(tp)
            x += font.hmtx_t[g][0]
        else:
            x += upem * 0.5
        x += sp
        n += 1
    width = (x - sp) if n else 0.0
    return pen.getCommands(), width, upem

def conv(el, inh=None):
    inh = inh or {}
    text = ''.join(el.itertext())
    if not text.strip():
        return None
    size = float(el.get('font-size') or inh.get('font-size') or 2)
    ls = float(el.get('letter-spacing') or inh.get('letter-spacing') or 0)
    fw = str(el.get('font-weight') or inh.get('font-weight') or '400')
    bold = fw in ('600', '700', '800', '900', 'bold', 'bolder')
    anchor = el.get('text-anchor') or inh.get('text-anchor') or 'start'
    x = float(el.get('x', '0'))
    y = float(el.get('y', '0'))
    fill = el.get('fill') or inh.get('fill') or '#000000'

    font = pick(text, bold)
    d, width, upem = build(text, font, size, ls)
    if not d:
        return None
    s = size / upem
    shift = 0.0
    if anchor == 'middle':
        shift = -width * s / 2.0
    elif anchor == 'end':
        shift = -width * s

    inner = ET.Element('{%s}g' % SVG, {
        'transform': 'translate(%.4f,%.4f) scale(%.6f,%.6f)' % (x + shift, y, s, -s)
    })
    ET.SubElement(inner, '{%s}path' % SVG, {'d': d, 'fill': fill})

    tr = el.get('transform')
    if tr:
        outer = ET.Element('{%s}g' % SVG, {'transform': tr})
        outer.append(inner)
        return outer
    return inner

def walk(parent, stats, inh=None):
    inh = inh or {}
    for child in list(parent):
        cur = dict(inh)
        for k in ('fill', 'font-size', 'font-weight', 'letter-spacing', 'text-anchor'):
            v = child.get(k)
            if v:
                cur[k] = v
        if child.tag == '{%s}text' % SVG:
            new = conv(child, inh)
            idx = list(parent).index(child)
            parent.remove(child)
            if new is not None:
                parent.insert(idx, new)
                stats['n'] += 1
        else:
            walk(child, stats, cur)

def main(src, dst):
    tree = ET.parse(src)
    root = tree.getroot()
    stats = {'n': 0}
    walk(root, stats)
    try:
        ET.indent(tree, space=' ')
    except Exception:
        pass
    tree.write(dst, encoding='utf-8', xml_declaration=True)
    left = len(list(root.iter('{%s}text' % SVG)))
    print('converted %d text -> path, remaining text: %d' % (stats['n'], left))
    print('bytes', os.path.getsize(dst))

if __name__ == '__main__':
    main(sys.argv[1], sys.argv[2])
