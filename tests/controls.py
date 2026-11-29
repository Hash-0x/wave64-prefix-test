"""Controles de sensibilidad: rompe los shaders a propósito y comprueba que la prueba da FAIL.

    python tests/controls.py [--reps N] [--adapter N] [--only TEXTO] [--exe RUTA]

Necesita haber compilado antes con build.bat. Cada control cambia un shader, lo compila
en una carpeta temporal y ejecuta el programa con --shaders. Como cada prueba tiene su
propio veredicto, una ejecución comprueba un control de cada prueba a la vez.

Cada control sale como «ok» (se detecta siempre), «~» (solo a veces: es una carrera) o
«MAL» (no se detecta nunca, o falla un shader que debe pasar).

Códigos de salida: 0 = ningún MAL; 1 = algún MAL; 2 = error (no compila, un cambio ya no
se aplica, falta el ejecutable...).
"""
import argparse
import glob
import os
import re
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SHADERS = ROOT / 'shaders'


class SetupError(Exception):
    pass


def drop(tag):
    """Quita las líneas de barrera que llevan ese comentario."""
    return (rf'(?m)^.*(?:WithGroupSync|SYNC)\(\);\s*// {re.escape(tag)}.*\n', '')


def flag(old, new):
    """Cambia una opción de dxc en vez del texto."""
    return ('flag', old, new)


def swap(old, new):
    return (re.escape(old), new.replace('\\', r'\\'))


SCAN_INT = [
    ('scan: sin barrera inicial', [drop('scan: inicial')]),
    ('scan: sin barrera tras leer', [drop('scan: tras leer')]),
    ('scan: sin barrera tras escribir', [drop('scan: tras escribir')]),
    ('ballot: sin barrera tras limpiar', [drop('ballot: tras limpiar')]),
    ('ballot: sin barrera tras votar', [drop('ballot: tras votar')]),
    ('ballot: sin barrera tras leer', [drop('ballot: tras leer')]),
    ('rama sin predicado', [swap('taken ? v : 0', 'v'), swap('taken ? 0 : v', 'v')]),
    ('la votación cuenta lanes inactivas', [swap('EmuBallot(wave, lane, active,', 'EmuBallot(wave, lane, true,')]),
    ('sin la mitad baja del ballot', [swap('countbits(b.x) + countbits(b.y & below)', 'countbits(b.y & below)')]),
    ('sin salida temprana', [swap('(acc & 15) != i && i + 1 < v', 'i + 1 < v')]),
]
SCAN_INT_256 = [
    ('ondas mezcladas en el ballot', [swap('EmuBallot(wave, lane', 'EmuBallot(0, lane')]),
    ('ondas mezcladas en la suma', [swap('lane >= offset', 'gi >= offset')]),
    ('votación solo con la onda 0', [swap('w < NUM_WAVES', 'w < 1')]),
]
NESTED = [
    ('el bucle interno ignora la máscara externa', [swap('= active && trips > 0', '= trips > 0')]),
    ('la votación interna cuenta inactivas', [swap('EmuBallot(wave, lane, inner,', 'EmuBallot(wave, lane, true,')]),
    ('sin salida interna', [swap('(acc & 7) != j && j + 1 < trips', 'j + 1 < trips')]),
    ('sin conteo posterior', [swap('acc += countbits(b.x) + countbits(b.y);', '')]),
]
DEEP = [c for c in SCAN_INT if c[0] != 'la votación cuenta lanes inactivas'] + [
    ('sin return', [swap('if ((acc & 31) == 5)', 'if (false)')]),
    ('el return no sale del bucle externo', [swap('active = false; mid', 'mid')]),
    ('el return no sale del bucle medio', [swap('mid = false; inner', 'inner')]),
    ('el recuento final cuenta a quien volvió', [swap('alive = false; active', 'active')]),
    ('reutiliza la votación anterior al return', [swap('countbits(after.x) + countbits(after.y)', 'countbits(bm.x) + countbits(bm.y)')]),
    ('el bucle medio ignora la máscara externa', [swap('= active && t2 > 0', '= t2 > 0')]),
    ('el bucle interno ignora la máscara media', [swap('bool inner    = mid;', 'bool inner    = true;')]),
    ('sin salida interna', [swap('(acc & 7) != k && k + 1 < t3', 'k + 1 < t3')]),
    ('sin recuento del bucle medio', [swap('acc += countbits(after.x) + countbits(after.y);', '')]),
    ('sin recuento final', [swap('if (alive) acc += 10000', 'if (false) acc += 10000')]),
]
FLOAT_COMMON = [
    ('inclusiva menos propio', [swap('(lane > 0) ? gsVal[gi - 1] : 0.0;', 'x;')]),
    ('sin el último paso', [swap('offset < LOGICAL_WAVE;', 'offset < 32;')]),
    ('orden de floats sin signo', [swap('(bits & 0x80000000u) ? ~bits : (bits | 0x80000000u)', 'bits')]),
]
FLOAT_256 = [
    ('ondas mezcladas en la suma', [swap('lane >= offset', 'gi >= offset')]),
    ('ondas mezcladas en el mínimo', [swap('gsMin[wave]', 'gsMin[0]')]),
    ('la exclusiva cruza de onda', [swap('(lane > 0) ? gsVal', '(gi > 0) ? gsVal')]),
]
FLOATS = [
    ('sin barrera inicial', [drop('inicial')]),
    ('sin barrera semilla', [drop('semilla')]),
    ('sin barrera tras leer', [drop('tras leer')]),
    ('sin barrera tras escribir', [drop('tras escribir')]),
    ('punto fijo truncado', [swap('int(round(x * 16384.0))', 'int(x * 16384.0)')]),
]
FLOAT_DIV = [
    ('scan: sin barrera inicial', [drop('scan: inicial')]),
    ('scan: sin barrera semilla', [drop('scan: semilla')]),
    ('scan: sin barrera tras leer', [drop('scan: tras leer')]),
    ('scan: sin barrera tras escribir', [drop('scan: tras escribir')]),
    ('min: sin barrera tras limpiar', [drop('min: tras limpiar')]),
    ('min: sin barrera tras votar', [drop('min: tras votar')]),
    ('min: sin barrera tras leer', [drop('min: tras leer')]),
    ('any: sin barrera tras limpiar', [drop('any: tras limpiar')]),
    ('any: sin barrera tras votar', [drop('any: tras votar')]),
    ('suma de la rama sin predicado', [swap('taken ? x : 0.0', 'x'), swap('taken ? 0.0 : x', 'x')]),
    ('suma del bucle sin predicado', [swap('active ? x : 0.0', 'x')]),
    ('mínimo sin predicado', [swap('if (active) InterlockedMin', 'InterlockedMin')]),
    ('sin salida por mínimo', [swap('!(acc < mn || (asuint(acc) & 7) == i + 1)', '!((asuint(acc) & 7) == i + 1)')]),
    ('sin salida por bits', [swap('!(acc < mn || (asuint(acc) & 7) == i + 1)', '!(acc < mn)')]),
]
# Entre esa lectura y el siguiente borrado de gsAny siempre hay otras barreras.
FLOAT_DIV_REDUNDANT = [('any: sin barrera tras leer (redundante)', [drop('any: tras leer')])]
FLOAT_DIV_256 = [('votación solo con la onda 0', [swap('if (active) InterlockedOr', 'if (active && gi < 64) InterlockedOr')])]


def float_exclusive(controls, returned):
    """'inclusiva menos propio' necesita además restar al devolver, distinto en cada shader."""
    return [(n, c + [returned] if n == 'inclusiva menos propio' else c) for n, c in controls]


FLOATS_ALL = FLOATS + float_exclusive(FLOAT_COMMON, swap('uint4(asuint(gsScan[gi])', 'uint4(asuint(gsScan[gi] - x)'))
FLOAT_DIV_ALL = FLOAT_DIV + float_exclusive(FLOAT_COMMON, swap('return gsScan[gi];', 'return gsScan[gi] - x;'))
# La suma del bucle externo no existe en NESTED, y «any: tras leer» deja de ser redundante.
FLOAT_NESTED_ALL = [c for c in FLOAT_DIV_ALL if c[0] != 'suma del bucle sin predicado'] + [
    ('any: sin barrera tras leer', [drop('any: tras leer')]),
    ('suma interna sin predicado', [swap('inner ? x : 0.0', 'x')]),
    ('el bucle interno ignora la máscara externa', [swap('= active && laps > 0', '= laps > 0')]),
    ('sin salida interna', [swap('(asuint(acc) & 7) != j + 1 && j + 1 < laps', 'j + 1 < laps')]),
    ('el mínimo posterior cuenta inactivas', [swap('EmuActiveMin(wave, lane, x, active)', 'EmuActiveMin(wave, lane, x, true)')]),
    ('sin mínimo posterior', [swap('= EmuActiveMin(wave, lane, x, active)', '= 0.0')]),
]

SPECIALS = [
    ('sin barrera inicial', [drop('inicial')]),
    ('sin barrera semilla', [drop('semilla')]),
    ('sin barrera tras leer', [drop('tras leer')]),
    ('sin barrera tras escribir', [drop('tras escribir')]),
    ('los NaN votan en mínimo y máximo', [swap('if ((bits & ~SIGN_BIT) <= INF_BITS)', 'if (true)')]),
    ('inclusiva menos propio', [swap('(lane > 0) ? FromBits(gsVal[gi - 1]) : (real)0.0', 'FromBits(bits)'),
                                swap('SumBits(gsScan[gi])', 'SumBits((real)(gsScan[gi] - FromBits(bits)))')]),
    ('sin el último paso', [swap('offset < LOGICAL_WAVE;', 'offset < 32;')]),
    ('orden de floats sin signo', [swap('(vote & SIGN_BIT) ? (~vote & ALL_BITS) : (vote | SIGN_BIT)', 'vote')]),
]
SPECIALS_256 = [
    ('ondas mezcladas en la suma', [swap('lane >= offset', 'gi >= offset')]),
    ('ondas mezcladas en el mínimo', [swap('gsMin[wave]', 'gsMin[0]')]),
    ('la exclusiva cruza de onda', [swap('(lane > 0) ? FromBits', '(gi > 0) ? FromBits')]),
]
PRESERVE = SPECIALS + [('compilado con denormales a cero', [flag('preserve', 'ftz')])]
FTZ = SPECIALS + [
    ('compilado con denormales conservados', [flag('ftz', 'preserve')]),
    ('el mínimo y el máximo conservan denormales', [swap('vote = bits & SIGN_BIT', 'vote = bits')]),
]
HALF = SPECIALS + [
    ('suma en 32 bits y redondea al final', [
        swap('groupshared real gsScan', 'groupshared float gsScan'),
        swap('FromBits(gsVal[gi - 1]) : (real)0.0', '(float)FromBits(gsVal[gi - 1]) : 0.0f'),
        swap('precise const real sum = add ? (real)(', 'precise const float sum = add ? ('),
        swap('SumBits(gsScan[gi])', 'SumBits((real)gsScan[gi])')]),
]

SPECIAL_DIV = [
    ('scan: sin barrera inicial', [drop('scan: inicial')]),
    ('scan: sin barrera semilla', [drop('scan: semilla')]),
    ('scan: sin barrera tras leer', [drop('scan: tras leer')]),
    ('scan: sin barrera tras escribir', [drop('scan: tras escribir')]),
    ('min: sin barrera tras limpiar', [drop('min: tras limpiar')]),
    ('min: sin barrera tras votar', [drop('min: tras votar')]),
    ('min: sin barrera tras leer', [drop('min: tras leer')]),
    ('any: sin barrera tras limpiar', [drop('any: tras limpiar')]),
    ('any: sin barrera tras votar', [drop('any: tras votar')]),
    ('suma de la rama sin predicado', [swap('taken ? bits : 0', 'bits'), swap('taken ? 0 : bits', 'bits')]),
    ('suma del bucle sin predicado', [swap('active ? bits : 0', 'bits')]),
    ('mínimo y máximo sin predicado', [swap('if (active && (bits', 'if ((bits')]),
    ('los NaN votan en mínimo y máximo', [swap('if (active && (bits & ~SIGN_BIT) <= INF_BITS)', 'if (active)')]),
    ('sale del bucle con un NaN', [swap('!(acc < lo || acc > hi)', '(acc >= lo && acc <= hi)')]),
    ('sin salida temprana', [swap('!(acc < lo || acc > hi) && ', '')]),
    ('sin salida por mínimo', [swap('!(acc < lo || acc > hi)', '!(acc > hi)')]),
    ('sin salida por máximo', [swap('!(acc < lo || acc > hi)', '!(acc < lo)')]),
    ('mínimo del bucle sin actualizar', [swap('FromBits(EmuMinMax(wave, lane, bits, active).x)',
                                               'FromBits(EmuMinMax(wave, lane, bits, taken).x)')]),
    ('inclusiva menos propio', [swap('(lane > 0) ? FromBits(gsVal[gi - 1]) : (real)0.0', 'FromBits(bits)'),
                                swap('return gsScan[gi];', 'return (real)(gsScan[gi] - FromBits(bits));')]),
    ('sin el último paso', [swap('offset < LOGICAL_WAVE;', 'offset < 32;')]),
    ('orden de floats sin signo', [swap('(vote & SIGN_BIT) ? (~vote & ALL_BITS) : (vote | SIGN_BIT)', 'vote')]),
]
SPECIAL_DIV_256 = SPECIALS_256 + [
    ('votación solo con la onda 0', [swap('if (active) InterlockedOr', 'if (active && gi < 64) InterlockedOr')])]
SPECIAL_NESTED = [x for x in SPECIAL_DIV if x[0] != 'suma del bucle sin predicado'] + [
    ('any: sin barrera tras leer', [drop('any: tras leer')]),
    ('suma interna sin predicado', [swap('inner ? bits : 0', 'bits')]),
    ('el bucle interno ignora la máscara externa', [swap('= active && laps > 0', '= laps > 0')]),
    ('sin salida interna', [swap('!(acc < lim) && j + 1 < laps', 'j + 1 < laps')]),
    ('sale del bucle interno con un NaN', [swap('!(acc < lim)', '(acc >= lim)')]),
    ('mínimo interno sin actualizar', [swap('EmuMinMax(wave, lane, bits, inner)', 'EmuMinMax(wave, lane, bits, active)')]),
]
DENORM = {'special_preserve': PRESERVE[-1:], 'special_ftz': FTZ[-2:], 'half': []}

# No se incluye salir del bucle por onda individual: deja hilos sin llegar a las
# barreras y puede colgar la GPU.
PREFIX = [
    ('sin ninguna barrera', [(r'(?m)^ *SYNC\(\);.*\n', '')]),
    ('sin barrera inicial', [drop('todos los valores iniciales')]),
    ('sin barrera tras leer', [drop('todos han leído')]),
    ('sin barrera tras escribir', [drop('todos han escrito')]),
    ('sin el último paso', [swap('offset < LOGICAL_WAVE;', 'offset < 32;')]),
]

G256 = ['-D', 'GROUP_SIZE=256']
N = ['-D', 'NESTED=1']
D = ['-D', 'DEEP=1']
T62 = ['-T', 'cs_6_2']
# .cso, título del veredicto, fuente, opciones de dxc, controles, controles redundantes
TESTS = [
    ('prefix_logical64', 'Ruta lógica de 64 hilos (groupshared + barreras)', 'prefix_logical64.hlsl', [], PREFIX, []),
    ('prefix_logical256', 'Ruta lógica de 64 hilos, grupos de 256', 'prefix_logical64.hlsl', G256,
     PREFIX + [('ondas mezcladas en la suma', [swap('lane >= offset', 'gi >= offset')])], []),
    ('divergence_logical64', 'Divergencia en 64 hilos lógicos', 'divergence.hlsl', [], SCAN_INT, []),
    ('divergence_logical256', 'Divergencia en 64 hilos lógicos, grupos de 256', 'divergence.hlsl', G256,
     SCAN_INT + SCAN_INT_256, []),
    ('nested_logical64', 'Bucles anidados en 64 hilos lógicos', 'divergence.hlsl', N, SCAN_INT + NESTED, []),
    ('nested_logical256', 'Bucles anidados en 64 hilos lógicos, grupos de 256', 'divergence.hlsl', N + G256,
     SCAN_INT + SCAN_INT_256 + NESTED, []),
    ('deep_logical64', 'Tres niveles con return en 64 hilos lógicos', 'divergence.hlsl', D, DEEP, []),
    ('deep_logical256', 'Tres niveles con return en 64 hilos lógicos, grupos de 256', 'divergence.hlsl', D + G256,
     DEEP + SCAN_INT_256, []),
    ('float_logical64', 'Floats en 64 hilos lógicos', 'floats.hlsl', [], FLOATS_ALL, []),
    ('float_logical256', 'Floats en 64 hilos lógicos, grupos de 256', 'floats.hlsl', G256, FLOATS_ALL + FLOAT_256, []),
    ('float_divergence_logical64', 'Floats con divergencia en 64 hilos lógicos', 'float_divergence.hlsl', [],
     FLOAT_DIV_ALL, FLOAT_DIV_REDUNDANT),
    ('float_divergence_logical256', 'Floats con divergencia en 64 hilos lógicos, grupos de 256',
     'float_divergence.hlsl', G256, FLOAT_DIV_ALL + FLOAT_DIV_256 + FLOAT_256, FLOAT_DIV_REDUNDANT),
    ('float_nested_logical64', 'Floats en bucles anidados en 64 hilos lógicos', 'float_divergence.hlsl', N,
     FLOAT_NESTED_ALL, []),
    ('float_nested_logical256', 'Floats en bucles anidados en 64 hilos lógicos, grupos de 256',
     'float_divergence.hlsl', N + G256, FLOAT_NESTED_ALL + FLOAT_DIV_256 + FLOAT_256, []),
    ('special_preserve_logical64', 'Casos especiales, denormales conservados en 64 hilos lógicos', 'specials.hlsl',
     T62 + ['-denorm', 'preserve'], PRESERVE, []),
    ('special_preserve_logical256', 'Casos especiales, denormales conservados en 64 hilos lógicos, grupos de 256',
     'specials.hlsl', T62 + ['-denorm', 'preserve'] + G256, PRESERVE + SPECIALS_256, []),
    ('special_ftz_logical64', 'Casos especiales, denormales a cero en 64 hilos lógicos', 'specials.hlsl',
     T62 + ['-denorm', 'ftz', '-D', 'FTZ=1'], FTZ, []),
    ('special_ftz_logical256', 'Casos especiales, denormales a cero en 64 hilos lógicos, grupos de 256',
     'specials.hlsl', T62 + ['-denorm', 'ftz', '-D', 'FTZ=1'] + G256, FTZ + SPECIALS_256, []),
    ('half_logical64', 'Casos especiales, float16_t en 64 hilos lógicos', 'specials.hlsl',
     T62 + ['-enable-16bit-types', '-D', 'HALF=1'], HALF, []),
    ('half_logical256', 'Casos especiales, float16_t en 64 hilos lógicos, grupos de 256', 'specials.hlsl',
     T62 + ['-enable-16bit-types', '-D', 'HALF=1'] + G256, HALF + SPECIALS_256, []),
] + [
    (f'{base}_{kind}_logical{size}', f'Especiales {where}, {title} en 64 hilos lógicos' + suffix, 'specials.hlsl',
     T62 + flags + ['-D', 'DIVERGENT=1'] + nested + extra, group + DENORM[base] + more, [])
    for kind, where, nested, group in (('div', 'con divergencia', [], SPECIAL_DIV),
                                       ('nested', 'en bucles anidados', N, SPECIAL_NESTED))
    for base, title, flags in (('special_preserve', 'denormales conservados', ['-denorm', 'preserve']),
                               ('special_ftz', 'denormales a cero', ['-denorm', 'ftz', '-D', 'FTZ=1']),
                               ('half', 'float16_t', ['-enable-16bit-types', '-D', 'HALF=1']))
    for size, suffix, extra, more in ((64, '', [], []), (256, ', grupos de 256', G256, SPECIAL_DIV_256))
]


def find_dxc():
    kits = glob.glob(r'C:\Program Files (x86)\Windows Kits\10\bin\*\x64\dxc.exe')
    dxc = shutil.which('dxc') or (max(kits) if kits else None)
    if not dxc:
        raise SetupError('No se encontró dxc.exe en el PATH ni en el Windows SDK.')
    return dxc


def compile_mutant(dxc, source, flags, edits, cso):
    text = (SHADERS / source).read_text(encoding='utf-8')
    for edit in edits:
        if edit[0] == 'flag':
            count = flags.count(edit[1])
            flags = [edit[2] if f == edit[1] else f for f in flags]
            pattern = edit[1]
        else:
            pattern, new = edit
            text, count = re.subn(pattern, new, text)
        if count == 0:
            raise SetupError(f'{source}: un cambio ya no se aplica (patrón {pattern!r}).')
    hlsl = cso.with_suffix('.hlsl')
    hlsl.write_text(text, encoding='utf-8')
    profile = [] if '-T' in flags else ['-T', 'cs_6_0']
    r = subprocess.run([dxc, *profile, '-E', 'main', '-HV', '2021', '-I', str(SHADERS), *flags,
                        '-Fo', str(cso), str(hlsl)], capture_output=True, text=True, errors='replace')
    if r.returncode != 0:
        raise SetupError(f'{source} no compila:\n{r.stderr}')


def run(exe, shader_dir, adapter):
    """Devuelve {título: True si PASS} con los veredictos de una ejecución."""
    cmd = [str(exe), '--shaders', str(shader_dir)] + (['--adapter', str(adapter)] if adapter is not None else [])
    r = subprocess.run(cmd, capture_output=True, encoding='utf-8', errors='replace', timeout=120)
    verdicts = {}
    for title in (t[1] for t in TESTS):
        m = re.search(rf'(?m)^{re.escape(title)}: (PASS|FAIL) ', r.stdout)
        if not m:
            raise SetupError(f'Sin veredicto de «{title}» (código {r.returncode}).\n{r.stderr}')
        verdicts[title] = m.group(1) == 'PASS'
    return verdicts


def main():
    ap = argparse.ArgumentParser(description='Controles de sensibilidad de wave64-prefix-test')
    ap.add_argument('--reps', type=int, default=10, help='ejecuciones por control (10)')
    ap.add_argument('--adapter', type=int, help='adaptador; 1 suele ser WARP, que no detecta todo')
    ap.add_argument('--only', default='', help='solo los controles cuyo «shader: nombre» contiene este texto')
    ap.add_argument('--exe', type=Path, default=ROOT / 'build' / 'bin' / 'wave64_prefix_test.exe')
    args = ap.parse_args()
    if args.reps < 1:
        raise SetupError('--reps debe ser al menos 1.')
    if not args.exe.exists():
        raise SetupError(f'No existe {args.exe}. Compila antes con build.bat.')
    dxc, built = find_dxc(), args.exe.parent / 'shaders'

    total = always = 0
    problems, sometimes = [], []
    with tempfile.TemporaryDirectory(prefix='w64_') as tmp:
        work = Path(tmp)
        # Ronda 0: shaders sin tocar. Después, un control de cada prueba por ronda.
        plans = [[(n, e, r) for group, r in ((c, False), (red, True)) for n, e in group if args.only in f'{cso}: {n}']
                 for cso, _, _, _, c, red in TESTS]
        if not any(plans):
            raise SetupError(f'Ningún control contiene «{args.only}».')
        for rnd in range(1 + max(map(len, plans))):
            if problems and rnd == 1:
                break  # con los originales en FAIL, los controles no dicen nada
            d = work / str(rnd)
            shutil.copytree(built, d)
            active = []
            for (cso, title, source, flags, *_), plan in zip(TESTS, plans):
                name, edits, redundant = ('original', [], True) if rnd == 0 or rnd > len(plan) else plan[rnd - 1]
                compile_mutant(dxc, source, flags, edits, d / f'{cso}.cso')
                active.append((cso, title, name, redundant))
            fails = {t[1]: 0 for t in TESTS}
            for _ in range(args.reps):
                for title, passed in run(args.exe, d, args.adapter).items():
                    fails[title] += not passed
            for cso, title, name, expect_pass in active:
                n = fails[title]
                mark = 'ok ' if n == (0 if expect_pass else args.reps) else 'MAL' if expect_pass or n == 0 else '~  '
                if not expect_pass:
                    total += 1
                    always += mark == 'ok '
                if mark == 'MAL':
                    problems.append((cso, name, expect_pass))
                elif mark == '~  ':
                    sometimes.append((cso, name, f'{n}/{args.reps}'))
                if name != 'original' or rnd == 0 or mark != 'ok ':
                    print(f'{mark} {cso:28} {name:46} FAIL {n}/{args.reps}', flush=True)

    never = sum(not expect_pass for *_, expect_pass in problems)
    print(f'\n{total} errores con {args.reps} ejecuciones de cada uno: {always} detectados siempre, '
          f'{len(sometimes)} a veces, {never} nunca.')
    for cso, name, rate in sometimes:
        print(f'  A veces ({rate}): {cso}: {name}')
    for cso, name, _ in problems:
        print(f'  MAL: {cso}: {name}')
    return 1 if problems else 0


if __name__ == '__main__':
    sys.stdout.reconfigure(encoding='utf-8')
    sys.stderr.reconfigure(encoding='utf-8')
    try:
        sys.exit(main())
    except (SetupError, subprocess.TimeoutExpired, OSError) as e:
        print(f'ERROR: {e}', file=sys.stderr)
        sys.exit(2)
