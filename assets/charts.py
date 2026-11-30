"""Genera los SVG de los README, en español e inglés: python assets/charts.py"""
import os
import re

OUT = os.path.dirname(os.path.abspath(__file__))

THEMES = {
    'light': dict(ink='#0b0b0b', sub='#52514e', grid='#e3e2de', axis='#b5b4ae', a='#2a78d6', b='#eb6834', tile='#f4f4f1', good='#0ca30c', low='#d9e8f9', high='#174f96'),
    'dark': dict(ink='#f0efec', sub='#c3c2b7', grid='#262b33', axis='#565c66', a='#3987e5', b='#d95926', tile='#161b22', good='#0ca30c', low='#15304f', high='#8abaf2'),
}
FONT = "font-family=\"system-ui,-apple-system,'Segoe UI',Helvetica,Arial,sans-serif\""


EN = {
    'Emulada = CPU': 'Emulated = CPU',
    'Suma prefija de 64 unos: emulada frente a física': 'Prefix sum of 64 ones: emulated vs. physical',
    'La ruta emulada sube de 0 a 63 y coincide con la CPU. La física sube de 0 a 31, vuelve a 0 en el índice 32 y termina en 31.':
        'The emulated path climbs from 0 to 63 and matches the CPU. The physical one climbs from 0 to 31, drops to 0 at index 32 and ends at 31.',
    'Coste de emular wave64 frente a la ruta física': 'Cost of emulating wave64 vs. the physical path',
    'Tiempo de GPU por dispatch en una RTX 4070 SUPER. Menos es mejor; 1 = ruta física.':
        'GPU time per dispatch on an RTX 4070 SUPER. Lower is better; 1 = physical path.',
    'Grupos de 64 hilos': 'Groups of 64 threads',
    'Grupos de 256 hilos': 'Groups of 256 threads',
    'ruta física': 'physical path',
    'Divergencia': 'Divergence',
    'Bucles anidados': 'Nested loops',
    'Tres niveles con return': 'Three levels with return',
    'Floats': 'Floats',
    'Floats con divergencia': 'Floats with divergence',
    'Floats en bucles anidados': 'Floats in nested loops',
    'Casos especiales': 'Special cases',
    'Especiales, denormales conservados': 'Specials, denormals preserved',
    'Especiales, denormales a cero': 'Specials, denormals flushed',
    'Especiales, float16_t': 'Specials, float16_t',
    'Especiales con divergencia': 'Specials with divergence',
    'Con divergencia, conservados': 'With divergence, preserved',
    'Con divergencia, a cero': 'With divergence, flushed',
    'Con divergencia, float16_t': 'With divergence, float16_t',
    'En bucles anidados, conservados': 'In nested loops, preserved',
    'En bucles anidados, a cero': 'In nested loops, flushed',
    'En bucles anidados, float16_t': 'In nested loops, float16_t',
    'Especiales anidados': 'Nested specials',
    'Contraste con ondas de 64 reales': 'Check against real 64-lane waves',
    'Suma exclusiva de enteros': 'Exclusive sum of integers',
    'Qué está probado': 'What has been tested',
    '29 de noviembre de 2026 · RTX 4070 SUPER y WARP': 'November 29, 2026 · RTX 4070 SUPER and WARP',
    '1 048 576': '1,048,576',
    'Prueba': 'Test',
    'Grupos de 64': 'Groups of 64',
    'Grupos de 256': 'Groups of 256',
    'Errores detectados': 'Errors detected',
    'Coste (física = ×1)': 'Cost (physical = ×1)',
    'PASS': 'PASS',
    'Falta': 'To do',
    'sin base comparable': 'no comparable baseline',
    'una onda de 64': 'one 64-lane wave',
    'Física': 'Physical',
    'dos ondas de 32': 'two 32-lane waves',
    'Suma prefija de 64 unos: cuanto más intenso, mayor es el resultado de ese hilo':
        'Prefix sum of 64 ones: the stronger the color, the larger the result of that thread',
    'pruebas de ondas en PASS': 'wave tests are PASS',
    'errores a propósito vistos': 'deliberate errors caught',
    'valores por prueba': 'values per test',
    'avisos de depuración': 'debug layer warnings',
    'Ondas y sincronización': 'Waves and synchronization',
    'lo que cuesta emular wave64': 'the cost of emulating wave64',
    'Enteros: idénticos bit a bit': 'Integers: identical bit for bit',
    'Lo caro es la divergencia': 'Divergence is the expensive part',
    'Memoria y streaming': 'Memory and streaming',
    'por fotograma a 60 fps desde NVMe': 'per frame at 60 fps from NVMe',
    'Leer por PCIe sin copiar: ×19,6–19,7': 'Reading over PCIe: ×19.6–19.7',
    'Cola de copia: 0,03 ms como mucho': 'Copy queue: 0.03 ms at most',
    'Fidelidad de las texturas': 'Texture fidelity',
    'Exactos': 'Exact',
    'BC6H y BC7, en la RTX y en WARP': 'BC6H and BC7, on the RTX and WARP',
    'BC1–BC5: hasta 7 pasos del ideal': 'BC1–BC5: up to 7 steps from ideal',
    'LOD de la RTX: hasta 0,74 niveles': 'RTX LOD: up to 0.74 levels away',
    'En curso': 'In progress',
    'Leer 4 MB de datos nuevos en cada dispatch': 'Reading 4 MB of new data in each dispatch',
    'Microsegundos, mediana. RTX 4070 SUPER por PCIe 4.0 x16. Menos es mejor.':
        'Microseconds, median. RTX 4070 SUPER over PCIe 4.0 x16. Lower is better.',
    'VRAM, ya residente': 'VRAM, already resident',
    'Copiada antes a la VRAM': 'Copied to VRAM first',
    'Directa por PCIe': 'Straight over PCIe',
    'Fotogramas que llegan tarde leyendo del disco': 'Frames that are late when reading from disk',
    'De 399 a 60 fps, con un NVMe Crucial P3 y la carga emulada. Menos es mejor.':
        'Out of 399 at 60 fps, with a Crucial P3 NVMe drive and the emulated load. Lower is better.',
    'BC1 y BC2': 'BC1 and BC2',
    'BC4 y BC5, UNORM': 'BC4 and BC5, UNORM',
    'BC4 y BC5, SNORM': 'BC4 and BC5, SNORM',
    'BC6H y BC7': 'BC6H and BC7',
    'Pedido en el mismo fotograma': 'Requested in the same frame',
    'Pedido 2 fotogramas antes': 'Requested 2 frames earlier',
    'Error máximo al decodificar texturas BC': 'Maximum error when decoding BC textures',
    'Pasos de 1/255 (1/127 con signo) frente al ideal, con bloques al azar. Menos es mejor.':
        'Steps of 1/255 (1/127 when signed) from the ideal, with random blocks. Lower is better.',
    'Lo que cuesta imitar las texturas BC1 de otra GPU': 'The cost of imitating BC1 textures from another GPU',
    'Milisegundos para 1024 × 1024 hilos con 16 muestras, mediana en la RTX. Cada lado tiene su escala.':
        'Milliseconds for 1024 × 1024 threads with 16 samples, median on the RTX. Each side has its own scale.',
    'Consecutivas, textura de 2048²': 'Consecutive, 2048² texture',
    'Al azar, textura de 8192²': 'Random, 8192² texture',
    'Hardware, BC1': 'Hardware, BC1',
    'Hardware, RGBA8 con BC1 de AMD': 'Hardware, RGBA8 from AMD BC1',
    'Hardware, BC1 pasado a BC7': 'Hardware, BC1 turned into BC7',
    'Filtro en el shader': 'Filter in the shader',
    'Todo en el shader, NVIDIA': 'All in the shader, NVIDIA',
    'Todo en el shader, AMD': 'All in the shader, AMD',
    'Todo, con bloques preparados': 'All, with prepared blocks',
    'Las tres hipótesis en un mismo fotograma': 'All three hypotheses in one frame',
    'Milisegundos de GPU, mediana, subiendo 48 MB por fotograma. Menos es mejor.':
        'GPU milliseconds, median, uploading 48 MB per frame. Lower is better.',
    'Cola de copia': 'Copy queue',
    'Cola directa': 'Direct queue',
    'Sin imitar nada': 'Nothing imitated',
    'Ondas emuladas': 'Emulated waves',
    'Texturas en el shader': 'Textures in the shader',
    'Las dos cosas': 'Both',
    '60 fps: 16,67 ms': '60 fps: 16.67 ms',
    'Error máximo al guardar en cada formato': 'Maximum error when storing in each format',
    'Pasos frente al ideal. Menos es mejor; la especificación admite 0,6.':
        'Steps from the ideal. Lower is better; the specification allows 0.6.',
    'límite: 0,6': 'limit: 0.6',
    '0,843 · no cumple': '0.843 · fails',
    '0,750 · no cumple': '0.750 · fails',
    '×1,5 · ×1,8 vs. sin barreras': '×1.5 · ×1.8 vs. no barriers',
}
EN.update({s: s for s in ('wave64-prefix-test', 'H1', 'H2', 'H3', 'RTX 4070 SUPER', 'WARP', 'BC3', 'RGBA8 UNORM', 'RGBA8 SRGB', 'RGB10A2 UNORM', 'R16 UNORM',
                          'R8 SNORM', 'D16 UNORM', 'D24 UNORM', '4 MB', '16 MB', '48 MB', '64 MB')})
LANG = 'es'


def tr(s):
    if LANG == 'es':
        return s
    if s in EN:
        return EN[s]
    s = re.sub(r'^(\d+) de (\d+)$', r'\1 / \2', s)
    if re.search(r'[^\W\d_]', s):
        raise KeyError(f'Falta la traducción de: {s}')
    return re.sub(r'(\d),(\d)', r'\1.\2', s)


def text(x, y, s, fill, size=13, anchor='start', weight=400):
    return (f'<text x="{x:.1f}" y="{y:.1f}" fill="{fill}" font-size="{size}" '
            f'text-anchor="{anchor}" font-weight="{weight}">{tr(s)}</text>')


def line(x1, y1, x2, y2, c, w=1, dash=''):
    d = f' stroke-dasharray="{dash}"' if dash else ''
    return f'<line x1="{x1:.1f}" y1="{y1:.1f}" x2="{x2:.1f}" y2="{y2:.1f}" stroke="{c}" stroke-width="{w}"{d}/>'


def svg(w, h, title, desc, body):
    title = tr(title)
    return (f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {w} {h}" width="{w}" height="{h}" role="img" '
            f'aria-labelledby="t d" {FONT}><title id="t">{title}</title><desc id="d">{desc}</desc>\n'
            + '\n'.join(body) + '\n</svg>\n')


def bar(x0, x1, y, h, c):
    r = min(4, x1 - x0)
    return (f'<path d="M{x0:.1f} {y:.1f}H{x1 - r:.1f}a{r:.1f} {r:.1f} 0 0 1 {r:.1f} {r:.1f}V{y + h - r:.1f}'
            f'a{r:.1f} {r:.1f} 0 0 1 -{r:.1f} {r:.1f}H{x0:.1f}Z" fill="{c}"/>')


def number(v):
    return f'{v:g}'.replace('.', ',')


# rows: (nombre, valor...), con un valor por serie; cada valor es un número o (número, etiqueta).
def bars(t, title, sub, rows, series, top, step, ref=None, unit='', left=210):
    W, L, R, T, bar_h = 880, left, 780, 96 if len(series) > 1 else 72, 20
    band = (bar_h + 2) * len(series) + 18
    B = T + band * len(rows)
    H = B + (50 if ref else 30)
    X = lambda v: L + (R - L) * v / top
    o = [text(0, 24, title, t['ink'], 18, weight=600), text(0, 47, sub, t['sub'], 13.5)]
    colors = (t['a'], t['b'])
    if len(series) > 1:
        x = L
        for c, name in zip(colors, series):
            o.append(f'<rect x="{x}" y="64" width="12" height="12" rx="3" fill="{c}"/>')
            o.append(text(x + 18, 75, name, t['sub'], 13.5))
            x += 50 + 8 * len(tr(name))
    for k in range(round(top / step) + 1):
        v = k * step
        o.append(line(X(v), T, X(v), B, t['axis'] if k == 0 else t['grid']))
        o.append(text(X(v), B + 20, unit + number(round(v, 3)) if k else '0', t['sub'], 12.5, 'middle'))
    if ref:
        o.append(line(X(ref[0]), T - 4, X(ref[0]), B + 3, t['ink'], 1.5, '4 4'))
        o.append(text(X(ref[0]), B + 41, ref[1], t['ink'], 13, 'middle', 600))
    desc = []
    for k, (name, *values) in enumerate(rows):
        y0 = T + band * k + 9
        o.append(text(L - 14, T + band * k + band / 2 + 5, name, t['ink'], 14, 'end'))
        pairs = [v if isinstance(v, tuple) else (v, unit + number(v)) for v in values]
        for n, (c, (v, label)) in enumerate(zip(colors, pairs)):
            y = y0 + n * (bar_h + 2)
            if v:
                o.append(bar(L, X(v), y, bar_h, c))
            x = X(v) + 8
            if ref and x - 4 < X(ref[0]) < x + 7 * len(label):
                x = X(ref[0]) + 8  # la etiqueta no pisa la línea de referencia
            o.append(text(x, y + bar_h / 2 + 5, label, t['ink'], 13.5, weight=600))
        desc.append(f'{tr(name)}: ' + ', '.join((f'{tr(n)} ' if n else '') + tr(p[1]) for n, p in zip(series, pairs)) + '.')
    return svg(W, H, title, f'{tr(sub)} ' + ' '.join(desc), o)


COST = [('Divergencia', 3.6, 4.7), ('Bucles anidados', 3.8, 6.4), ('Tres niveles con return', 4.6, 8.7),
        ('Floats con divergencia', 3.2, 3.4),
        ('Floats en bucles anidados', 2.8, 3.9), ('Casos especiales', 1.3, 1.2),
        ('Especiales con divergencia', 1.7, 1.6), ('Especiales anidados', 1.7, 1.7)]


def cost(t):
    return bars(t, 'Coste de emular wave64 frente a la ruta física',
                'Tiempo de GPU por dispatch en una RTX 4070 SUPER. Menos es mejor; 1 = ruta física.',
                COST, ('Grupos de 64 hilos', 'Grupos de 256 hilos'), 10, 1, (1, 'ruta física'), '×')


def pcie(t):
    return bars(t, 'Leer 4 MB de datos nuevos en cada dispatch',
                'Microsegundos, mediana. RTX 4070 SUPER por PCIe 4.0 x16. Menos es mejor.',
                [('VRAM, ya residente', 16.4), ('Copiada antes a la VRAM', (190, '189,4–190,5')), ('Directa por PCIe', (322, '321,5–322,6'))],
                ('',), 350, 50)


def disk(t):
    return bars(t, 'Fotogramas que llegan tarde leyendo del disco',
                'De 399 a 60 fps, con un NVMe Crucial P3 y la carga emulada. Menos es mejor.',
                [('4 MB', (.5, '0–1'), 0), ('16 MB', 0, 0), ('48 MB', (4, '2–6'), (.5, '0–1')), ('64 MB', 399, (124.5, '116–133'))],
                ('Pedido en el mismo fotograma', 'Pedido 2 fotogramas antes'), 400, 100, left=110)


def bc(t):
    return bars(t, 'Error máximo al decodificar texturas BC',
                'Pasos de 1/255 (1/127 con signo) frente al ideal, con bloques al azar. Menos es mejor.',
                [('BC1 y BC2', (5.4, '5,40'), 1.65), ('BC3', (6.6, '6,60'), 1.65), ('BC4 y BC5, UNORM', 6.75, .003),
                 ('BC4 y BC5, SNORM', 7.09, .004), ('BC6H y BC7', 0, 0)],
                ('RTX 4070 SUPER', 'WARP'), 8, 1, left=170)


def output(t):
    return bars(t, 'Error máximo al guardar en cada formato',
                'Pasos frente al ideal. Menos es mejor; la especificación admite 0,6.',
                [('RGBA8 UNORM', .562, (.5, '0,500')), ('RGBA8 SRGB', (.6, '0,600'), (.843, '0,843 · no cumple')),
                 ('RGB10A2 UNORM', .562, (.5, '0,500')), ('R16 UNORM', .562, .502), ('R8 SNORM', .562, (.5, '0,500')),
                 ('D16 UNORM', .561, .502), ('D24 UNORM', .563, (.75, '0,750 · no cumple'))],
                ('RTX 4070 SUPER', 'WARP'), 1, .2, (.6, 'límite: 0,6'), left=150)


def frame(t):
    return bars(t, 'Las tres hipótesis en un mismo fotograma',
                'Milisegundos de GPU, mediana, subiendo 48 MB por fotograma. Menos es mejor.',
                [('Sin imitar nada', (5.405, '5,29–5,52'), (7.615, '7,26–7,97')), ('Ondas emuladas', (11.88, '11,46–12,30'), (14.155, '13,62–14,69')),
                 ('Texturas en el shader', (19.555, '19,10–20,01'), (21.535, '21,19–21,88')), ('Las dos cosas', (25.89, '25,44–26,34'), (27.94, '27,25–28,63'))],
                ('Cola de copia', 'Cola directa'), 30, 5, (16.67, '60 fps: 16,67 ms'), left=180)


IMITATE = [('Hardware, BC1', (.0465, '0,044–0,049'), (.462, '0,462')),
           ('Hardware, RGBA8 con BC1 de AMD', (.046, '0,046'), (4.82, '4,71–4,93')),
           ('Hardware, BC1 pasado a BC7', (.045, '0,045'), (2.04, '1,96–2,12')),
           ('Filtro en el shader', (.1215, '0,121–0,122'), (.512, '0,468–0,556')),
           ('Todo en el shader, NVIDIA', (.377, '0,376–0,378'), (.517, '0,469–0,565')),
           ('Todo en el shader, AMD', (.2865, '0,286–0,287'), (.5685, '0,566–0,571')),
           ('Todo, con bloques preparados', (.204, '0,204'), (2.09, '2,05–2,13'))]


def imitate(t):
    title = 'Lo que cuesta imitar las texturas BC1 de otra GPU'
    sub = 'Milisegundos para 1024 × 1024 hilos con 16 muestras, mediana en la RTX. Cada lado tiene su escala.'
    W, T, band = 880, 104, 38
    B = T + band * len(IMITATE)
    o = [text(0, 24, title, t['ink'], 18, weight=600), text(0, 47, sub, t['sub'], 13.5)]
    for k, (name, *_) in enumerate(IMITATE):
        o.append(text(236, T + band * k + band / 2 + 5, name, t['ink'], 14, 'end'))
    for n, (head, L, top, step) in enumerate((('Consecutivas, textura de 2048²', 250, .4, .1), ('Al azar, textura de 8192²', 580, 5, 1))):
        X = lambda v: L + 200 * v / top
        o.append(text(L, T - 18, head, t['ink'], 14, weight=600))
        for k in range(round(top / step) + 1):
            o.append(line(X(k * step), T, X(k * step), B, t['axis'] if k == 0 else t['grid']))
            o.append(text(X(k * step), B + 20, number(round(k * step, 1)), t['sub'], 12.5, 'middle'))
        for k, row in enumerate(IMITATE):
            v, label = row[n + 1]
            o.append(bar(L, X(v), T + band * k + 9, 20, t['a']))
            o.append(text(X(v) + 8, T + band * k + band / 2 + 5, label, t['ink'], 13.5, weight=600))
    return svg(W, B + 34, title, f'{tr(sub)} ' + ' '.join(f'{tr(n)}: {tr(a[1])} / {tr(b[1])}.' for n, a, b in IMITATE), o)


def mix(t, f):
    a, b = (tuple(int(t[k][i:i + 2], 16) for i in (1, 3, 5)) for k in ('low', 'high'))
    return '#' + ''.join(f'{round(x + (y - x) * f):02x}' for x, y in zip(a, b))


def hero(t):
    o = [text(0, 46, 'wave64-prefix-test', t['ink'], 42, weight=700)]
    for y, name, what, wave in ((84, 'Emulada = CPU', 'una onda de 64', 64), (150, 'Física', 'dos ondas de 32', 32)):
        o.append(text(0, y + 16, name, t['ink'], 16, weight=600))
        o.append(text(0, y + 36, what, t['sub'], 14))
        X = lambda i: 160 + i * 11.1 + (10 if i >= wave else 0)
        for i in range(64):
            o.append(f'<rect x="{X(i):.1f}" y="{y}" width="9.1" height="34" rx="2.5" fill="{mix(t, i % wave / 63)}"/>')
        for i in range(0, 64, wave):
            o.append(text(X(i), y + 50, '0', t['sub'], 12.5))
            o.append(text(X(i + wave - 1) + 9.1, y + 50, str(wave - 1), t['sub'], 12.5, 'end'))
    o.append(text(160, 226, 'Suma prefija de 64 unos: cuanto más intenso, mayor es el resultado de ese hilo', t['sub'], 13.5))
    return svg(890, 236, 'Suma prefija de 64 unos: emulada frente a física',
               tr('La ruta emulada sube de 0 a 63 y coincide con la CPU. La física sube de 0 a 31, vuelve a 0 en el índice 32 y termina en 31.'), o)


CARDS = [('H1', 'Ondas y sincronización', '×1,2–×8,7', 'lo que cuesta emular wave64', 'Enteros: idénticos bit a bit', 'Lo caro es la divergencia'),
         ('H2', 'Memoria y streaming', '48 MB', 'por fotograma a 60 fps desde NVMe', 'Cola de copia: 0,03 ms como mucho', 'Leer por PCIe sin copiar: ×19,6–19,7'),
         ('H3', 'Fidelidad de las texturas', 'Exactos', 'BC6H y BC7, en la RTX y en WARP', 'BC1–BC5: hasta 7 pasos del ideal', 'LOD de la RTX: hasta 0,74 niveles')]


# Una imagen por tarjeta, para que en el móvil se apilen.
def card(t, tag, name, value, label, first, second):
    o = [f'<rect width="284" height="256" rx="10" fill="{t["tile"]}"/>', text(18, 32, tag, t['sub'], 15, weight=700),
         text(266, 32, 'En curso', t['sub'], 13, 'end'), text(18, 60, name, t['ink'], 17, weight=600),
         text(18, 116, value, t['ink'], 38, weight=600), text(18, 144, label, t['sub'], 14.5), line(18, 166, 266, 166, t['axis'])]
    for n, s in enumerate((first, second)):
        o.append(f'<circle cx="22" cy="{192 + n * 30}" r="4" fill="{t["a"]}"/>')
        o.append(text(34, 197 + n * 30, s, t['ink'], 13.5))
    return svg(284, 256, name, f'{tr(value)} {tr(label)}. {tr(first)}. {tr(second)}.', o)


# Prueba, grupos de 64, grupos de 256, errores detectados en la GPU, coste frente a la física
TESTS = [
    ('Suma exclusiva de enteros', True, True, (5, 6), '×1,5 · ×1,8 vs. sin barreras'),
    ('Divergencia', True, True, (10, 13), '×3,6 · ×4,7'),
    ('Bucles anidados', True, True, (14, 17), '×3,8 · ×6,4'),
    ('Tres niveles con return', True, True, (19, 22), '×4,6 · ×8,7'),
    ('Floats', True, True, (8, 11), 'sin base comparable'),
    ('Floats con divergencia', True, True, (17, 21), '×3,2 · ×3,4'),
    ('Floats en bucles anidados', True, True, (22, 26), '×2,8 · ×3,9'),
    ('Especiales, denormales conservados', True, True, (9, 12), '×1,3 · ×1,2'),
    ('Especiales, denormales a cero', True, True, (10, 13), '×1,3 · ×1,2'),
    ('Especiales, float16_t', True, True, (9, 12), '×1,2 · ×1,2'),
    ('Con divergencia, conservados', True, True, (22, 26), '×1,7 · ×1,6'),
    ('Con divergencia, a cero', True, True, (23, 27), '×1,7 · ×1,7'),
    ('Con divergencia, float16_t', True, True, (21, 25), '×1,5 · ×1,4'),
    ('En bucles anidados, conservados', True, True, (27, 31), '×1,7 · ×1,7'),
    ('En bucles anidados, a cero', True, True, (28, 32), '×1,7 · ×1,7'),
    ('En bucles anidados, float16_t', True, True, (26, 30), '×1,4 · ×1,5'),
    ('Contraste con ondas de 64 reales', False, False, (), ''),
]


def state(x, y, done, t):
    if done:
        return (f'<circle cx="{x}" cy="{y}" r="9" fill="{t["good"]}"/>'
                f'<path d="M{x - 4} {y}l3 3.2 5.4-6" fill="none" stroke="#ffffff" stroke-width="2" '
                f'stroke-linecap="round" stroke-linejoin="round"/>' + text(x + 17, y + 4.5, 'PASS', t['ink'], 13, weight=600))
    return (f'<circle cx="{x}" cy="{y}" r="8" fill="none" stroke="{t["axis"]}" stroke-width="1.5" stroke-dasharray="3 3"/>'
            + text(x + 17, y + 4.5, 'Falta', t['sub'], 13))


PASSED, ERRORS = sum(a + b for _, a, b, _, _ in TESTS), sum(sum(e) for _, _, _, e, _ in TESTS)
TILES = [(f'{PASSED} de {PASSED}', 'pruebas de ondas en PASS'), (f'{ERRORS} de {ERRORS}', 'errores a propósito vistos'),
         ('1 048 576', 'valores por prueba'), ('0', 'avisos de depuración')]


def tile(t, value, label):
    o = [f'<rect width="208" height="96" rx="10" fill="{t["tile"]}"/>', text(16, 46, value, t['ink'], 28, weight=600), text(16, 75, label, t['sub'], 13.5)]
    if label == TILES[0][1]:
        o.append(f'<circle cx="184" cy="35" r="10" fill="{t["good"]}"/><path d="M179 35l3.6 3.8 6.2-7" fill="none" '
                 'stroke="#ffffff" stroke-width="2" stroke-linecap="round" stroke-linejoin="round"/>')
    return svg(208, 96, label, tr(value), o)


def progress(t):
    W, row, top, cols = 880, 42, 100, (16, 292, 412, 532, 706)
    H = top + row * len(TESTS) + 12
    o = [text(0, 24, 'Qué está probado', t['ink'], 18, weight=600),
         text(0, 46, '29 de noviembre de 2026 · RTX 4070 SUPER y WARP', t['sub'])]
    for x, s in zip(cols, ('Prueba', 'Grupos de 64', 'Grupos de 256', 'Errores detectados', 'Coste (física = ×1)')):
        o.append(text(x if x == 16 else x - 9, top - 16, s, t['sub'], 12.5))
    for k, (name, a, b, errs, price) in enumerate(TESTS):
        y = top + row * k
        o.append(line(0, y, W, y, t['axis'] if k == 0 else t['grid']))
        m = y + row / 2
        o.append(text(cols[0], m + 4.5, name, t['ink'] if a or b else t['sub'], 14))
        o.append(state(cols[1], m, a, t))
        o.append(state(cols[2], m, b, t))
        o.append(text(cols[3] - 9, m + 4.5, ' · '.join(f'{e}/{e}' for e in errs) or '—', t['ink'] if errs else t['sub'], 13))
        o.append(text(cols[4] - 9, m + 4.5, price or '—', t['ink'] if price else t['sub'], 13))
    o.append(line(0, H - 12, W, H - 12, t['grid']))
    return svg(W, H, 'Qué está probado',
               ' '.join(f'{tr("Falta")}: {tr(n)}.' for n, a, b, _, _ in TESTS if not (a and b)), o)


FIGURES = {f.__name__: f for f in (hero, progress, cost, pcie, disk, bc, imitate, frame, output)}
FIGURES.update({f'tile{k + 1}': lambda t, v=v: tile(t, *v) for k, v in enumerate(TILES)})
FIGURES.update({f'card{k + 1}': lambda t, v=v: card(t, *v) for k, v in enumerate(CARDS)})
for LANG, suffix in (('es', ''), ('en', '-en')):
    for name, t in THEMES.items():
        for file, make in FIGURES.items():
            with open(f'{OUT}/{file}{suffix}-{name}.svg', 'w', encoding='utf-8', newline='\n') as h:
                h.write(make(t))
