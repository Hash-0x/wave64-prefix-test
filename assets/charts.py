"""Genera los SVG del README: python assets/charts.py"""
import os

OUT = os.path.dirname(os.path.abspath(__file__))

THEMES = {
    'light': dict(ink='#0b0b0b', sub='#52514e', grid='#e3e2de', axis='#b5b4ae', a='#2a78d6', b='#eb6834', tile='#f4f4f1', good='#0ca30c'),
    'dark': dict(ink='#f0efec', sub='#c3c2b7', grid='#262b33', axis='#565c66', a='#3987e5', b='#d95926', tile='#161b22', good='#0ca30c'),
}
FONT = "font-family=\"system-ui,-apple-system,'Segoe UI',Helvetica,Arial,sans-serif\""


def text(x, y, s, fill, size=13, anchor='start', weight=400):
    return (f'<text x="{x:.1f}" y="{y:.1f}" fill="{fill}" font-size="{size}" '
            f'text-anchor="{anchor}" font-weight="{weight}">{s}</text>')


def line(x1, y1, x2, y2, c, w=1, dash=''):
    d = f' stroke-dasharray="{dash}"' if dash else ''
    return f'<line x1="{x1:.1f}" y1="{y1:.1f}" x2="{x2:.1f}" y2="{y2:.1f}" stroke="{c}" stroke-width="{w}"{d}/>'


def svg(w, h, title, desc, body):
    return (f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {w} {h}" width="{w}" height="{h}" role="img" '
            f'aria-labelledby="t d" {FONT}><title id="t">{title}</title><desc id="d">{desc}</desc>\n'
            + '\n'.join(body) + '\n</svg>\n')


def prefix(t):
    W, H, L, R, T, B = 880, 330, 48, 690, 84, 284
    X = lambda i: L + (R - L) * i / 63
    Y = lambda v: B - (B - T) * v / 64
    o = [text(0, 24, 'Suma prefija de 64 unos', t['ink'], 18, weight=600),
         text(0, 46, 'La onda física de 32 lanes reinicia en el índice 32; la traducción a 64 hilos lógicos no.', t['sub'])]
    for v in (0, 16, 32, 48, 64):
        o.append(line(L, Y(v), R, Y(v), t['axis'] if v == 0 else t['grid']))
        o.append(text(L - 10, Y(v) + 4, str(v), t['sub'], 12, 'end'))
    for i in (0, 16, 32, 48, 63):
        o.append(text(X(i), B + 20, str(i), t['sub'], 12, 'middle'))
    o.append(text((L + R) / 2, B + 40, 'Índice del hilo en el grupo', t['sub'], 12, 'middle'))
    o.append(f'<polyline points="{X(0):.1f},{Y(0):.1f} {X(63):.1f},{Y(63):.1f}" fill="none" stroke="{t["a"]}" stroke-width="2" stroke-linecap="round"/>')
    o.append(line(X(31), Y(31), X(32), Y(0), t['axis'], 1, '2 3'))
    for p, q in ((0, 31), (32, 63)):
        o.append(f'<polyline points="{X(p):.1f},{Y(0):.1f} {X(q):.1f},{Y(31):.1f}" fill="none" stroke="{t["b"]}" stroke-width="2" stroke-dasharray="7 5"/>')
    for i, v, c in ((63, 63, t['a']), (63, 31, t['b']), (32, 0, t['b'])):
        o.append(f'<circle cx="{X(i):.1f}" cy="{Y(v):.1f}" r="4.5" fill="{c}"/>')
    o.append(text(R + 16, Y(63) - 2, 'Emulada = CPU', t['ink'], 13, weight=600))
    o.append(text(R + 16, Y(63) + 16, 'termina en 63', t['sub'], 12))
    o.append(text(R + 16, Y(31) - 2, 'Física (32 lanes)', t['ink'], 13, weight=600))
    o.append(text(R + 16, Y(31) + 16, 'termina en 31', t['sub'], 12))
    return svg(W, H, 'Suma prefija de 64 unos: emulada frente a física',
               'La ruta emulada sube de 0 a 63 y coincide con la CPU. La física sube de 0 a 31, vuelve a 0 en el índice 32 y termina en 31.', o)


COST = [('Divergencia', 3.6, 4.7), ('Bucles anidados', 3.8, 6.4), ('Tres niveles con return', 4.6, 8.7),
        ('Floats con divergencia', 3.2, 3.4),
        ('Floats en bucles anidados', 2.8, 3.9)]


def cost(t):
    W, L, R, T, band, bar = 880, 190, 820, 96, 62, 20
    B = T + band * len(COST)
    H = B + 52
    X = lambda v: L + (R - L) * v / 10
    o = [text(0, 24, 'Coste de emular wave64 frente a la ruta física', t['ink'], 18, weight=600),
         text(0, 46, 'Tiempo de GPU por dispatch en una RTX 4070 SUPER. Menos es mejor; 1 = ruta física.', t['sub'])]
    for k, (c, name) in enumerate(((t['a'], 'Grupos de 64 hilos'), (t['b'], 'Grupos de 256 hilos'))):
        x = L + k * 170
        o.append(f'<rect x="{x}" y="64" width="12" height="12" rx="3" fill="{c}"/>')
        o.append(text(x + 18, 74.5, name, t['sub'], 12.5))
    for v in range(0, 11):
        o.append(line(X(v), T, X(v), B, t['axis'] if v == 0 else t['grid']))
        o.append(text(X(v), B + 19, f'×{v}' if v else '0', t['sub'], 12, 'middle'))
    for k, (name, a, b) in enumerate(COST):
        y0 = T + band * k + (band - 2 * bar - 2) / 2
        o.append(text(L - 14, T + band * k + band / 2 + 4.5, name, t['ink'], 13.5, 'end'))
        for j, (v, c) in enumerate(((a, t['a']), (b, t['b']))):
            y, x, r = y0 + j * (bar + 2), X(v), 4
            o.append(f'<path d="M{L} {y:.1f}H{x - r:.1f}a{r} {r} 0 0 1 {r} {r}V{y + bar - r:.1f}a{r} {r} 0 0 1 -{r} {r}H{L}Z" fill="{c}"/>')
            o.append(text(x + 8, y + bar / 2 + 4.5, f'×{v}'.replace('.', ','), t['ink'], 13, weight=600))
    o.append(line(X(1), T, X(1), B + 2, t['ink'], 1.5, '4 4'))
    o.append(text(X(1), B + 38, 'ruta física', t['sub'], 12, 'middle'))
    return svg(W, H, 'Coste de emular wave64 frente a la ruta física',
               'Divergencia: 3,6 con grupos de 64 y 4,7 con 256. Bucles anidados: 3,8 y 6,4. Tres niveles con return: 4,6 y 8,7. Floats con divergencia: 3,2 y 3,4. Floats en bucles anidados: 2,8 y 3,9.', o)


# Prueba, grupos de 64, grupos de 256, errores detectados en la GPU, coste frente a la física
TESTS = [
    ('Suma exclusiva de enteros', True, True, (5, 6), '×1,5 · ×1,8 vs. sin barreras'),
    ('Divergencia', True, True, (10, 13), '×3,6 · ×4,7'),
    ('Bucles anidados', True, True, (14, 17), '×3,8 · ×6,4'),
    ('Tres niveles con return', True, True, (19, 22), '×4,6 · ×8,7'),
    ('Floats', True, True, (8, 11), 'sin base comparable'),
    ('Floats con divergencia', True, True, (17, 21), '×3,2 · ×3,4'),
    ('Floats en bucles anidados', True, True, (22, 26), '×2,8 · ×3,9'),
    ('NaN, infinitos y denormales', False, False, (), ''),
]


def state(x, y, done, t):
    if done:
        return (f'<circle cx="{x}" cy="{y}" r="9" fill="{t["good"]}"/>'
                f'<path d="M{x - 4} {y}l3 3.2 5.4-6" fill="none" stroke="#ffffff" stroke-width="2" '
                f'stroke-linecap="round" stroke-linejoin="round"/>' + text(x + 17, y + 4.5, 'PASS', t['ink'], 13, weight=600))
    return (f'<circle cx="{x}" cy="{y}" r="8" fill="none" stroke="{t["axis"]}" stroke-width="1.5" stroke-dasharray="3 3"/>'
            + text(x + 17, y + 4.5, 'Falta', t['sub'], 13))


def progress(t):
    W, row, top, cols = 880, 42, 214, (16, 292, 412, 532, 706)
    H = top + row * len(TESTS) + 12
    passed = sum(a + b for _, a, b, _, _ in TESTS)
    errors = sum(sum(e) for _, _, _, e, _ in TESTS)
    o = [text(0, 24, 'Qué está probado', t['ink'], 18, weight=600),
         text(0, 46, '29 de noviembre de 2026 · RTX 4070 SUPER y WARP', t['sub'])]
    tiles = ((f'{passed} de {passed}', 'pruebas ejecutadas en PASS'),
             (f'{errors} de {errors}', 'errores a propósito detectados por la GPU'),
             ('1 048 576', 'valores comparados en cada prueba'))
    for k, (value, label) in enumerate(tiles):
        x = k * 298
        o.append(f'<rect x="{x}" y="66" width="284" height="88" rx="8" fill="{t["tile"]}"/>')
        o.append(text(x + 18, 106, value, t['ink'], 27, weight=600))
        o.append(text(x + 18, 134, label, t['sub'], 12.5))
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
               f'{passed} pruebas ejecutadas en PASS y {errors} errores detectados. Faltan NaN, infinitos y denormales.', o)


for name, t in THEMES.items():
    for f, make in (('prefix', prefix), ('cost', cost), ('progress', progress)):
        with open(f'{OUT}/{f}-{name}.svg', 'w', encoding='utf-8', newline='\n') as h:
            h.write(make(t))
