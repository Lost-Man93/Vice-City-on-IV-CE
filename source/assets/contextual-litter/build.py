#!/usr/bin/env python3
"""Reproducible preparation only; no installation/launch/canonical-source writes."""
from pathlib import Path
import argparse
import json
import sys

from wpfl_litter import Writer, View, sha, write_new

TEXTURES = None
EXPECTED_INPUT = 'd8d534052b7e982761dc2035dadd2ca60fdadb5baa289abf39ed514601a6e4be'


def build(raw, *, include_rubbish=True):
    if sha(raw) != EXPECTED_INPUT:
        raise ValueError('Effective core WPFL changed; review the new input before building')
    w = Writer(raw)
    textures = {}
    drawables = {}
    specs = [('vc_newspaper01', 'newspapers', 'newspaper_01'),
             ('vc_newspaper02', 'newspapers', 'newspaper_02'),
             ('vc_gameleaf01', 'coins_leaves', 'leaf_01'),
             ('vc_gameleaf02', 'coins_leaves', 'leaf_02')]
    inputs = []
    for name, texture_template, mesh_template in specs:
        path = TEXTURES / (name + '.dds')
        dds = path.read_bytes()
        textures[name] = w.texture(name, texture_template, dds)
        drawables[name] = w.drawable(name, mesh_template, textures[name], normalize_uv=True)
        inputs.append({'name': name, 'path': str(path), 'sha256': sha(dds),
                       'texture_template': texture_template, 'mesh_template': mesh_template})
    paper_pairs = [(name, drawables[name]) for name in ('vc_newspaper01', 'vc_newspaper02')]
    leaves_pairs = w.source.drawable_pairs('amb_leaves_windy') + [(name, drawables[name]) for name in ('vc_gameleaf01', 'vc_gameleaf02')]
    paper = w.particle('vc_litter_newspapers', 'wind_debris_paper', paper_pairs)
    mail = w.particle('vc_litter_mail', 'wind_debris_mail', w.source.drawable_pairs('wind_debris_mail'))
    leaves = w.particle('vc_litter_leaves', 'amb_leaves_windy', leaves_pairs)
    event_count = 3 if include_rubbish else 2
    rate = 0.65 / event_count
    paper_emitter = w.emitter('vc_litter_newspapers', 'wind_debris_paper', rate=rate,
                              life=(3.5, 4.0), domain_template='amb_receipts_windy', duration=8.0)
    mail_emitter = w.emitter('vc_litter_mail', 'wind_debris_paper', rate=rate,
                             life=(3.5, 4.0), domain_template='amb_receipts_windy', duration=8.0)
    leaf_emitter = w.emitter('vc_litter_leaves', 'amb_leaves_windy', rate=0.65, life=(3.5, 4.0), duration=8.0)
    paper_events = [
        {'template_effect': 'wind_debris', 'template_particle': 'wind_debris_paper',
         'particle': ('vc_litter_newspapers', paper), 'emitter': ('vc_litter_newspapers', paper_emitter)},
        {'template_effect': 'wind_debris', 'template_particle': 'wind_debris_mail',
         'particle': ('vc_litter_mail', mail), 'emitter': ('vc_litter_mail', mail_emitter)}]
    if include_rubbish:
        rubbish = w.particle('vc_litter_rubbish', 'amb_rubbish_windy', w.source.drawable_pairs('amb_rubbish_windy'))
        rubbish_emitter = w.emitter('vc_litter_rubbish', 'amb_rubbish_windy', rate=rate, life=(3.5, 4.0), duration=8.0)
        paper_events.append({'template_effect': 'ambient_rubbish_windy', 'template_particle': 'amb_rubbish_windy',
                             'particle': ('vc_litter_rubbish', rubbish), 'emitter': ('vc_litter_rubbish', rubbish_emitter)})
    w.effect('vc_litter_paper', 'wind_debris', paper_events, remove_evolution=False, motion_only=True, duration=8.0)
    w.effect('vc_litter_leaves', 'ambient_leaves_windy', [
        {'template_effect': 'ambient_leaves_windy', 'template_particle': 'amb_leaves_windy',
         'particle': ('vc_litter_leaves', leaves), 'emitter': ('vc_litter_leaves', leaf_emitter)}], remove_evolution=False, motion_only=True, duration=8.0)
    # Explicit root decision: prevent the automatic world effect from bypassing
    # the context controller. Original stored record/event bytes stay intact.
    w.effect('wind_debris', 'wind_debris', [], remove_evolution=True, replace_existing=True)
    candidate, report = w.finish()
    current = View(candidate)
    report['texture_inputs'] = inputs
    report['emitter_summaries'] = [current.emitter_summary(name) for name in ('vc_litter_newspapers', 'vc_litter_mail', 'vc_litter_leaves') + (('vc_litter_rubbish',) if include_rubbish else ())]
    report['effect_graphs'] = {}
    for name in ('vc_litter_paper', 'vc_litter_leaves', 'wind_debris'):
        rows = []
        for event in current.events(name):
            row = {k: (hex(v) if isinstance(v, int) else v) for k, v in event.items()}
            row['drawables'] = [{'name': n, 'pointer': hex(p)} for n, p in current.drawable_pairs(event['particle'])]
            row['motion_evolution'] = current.evolution_summary(current.u((event['pointer'] & 0x0fffffff) + 0xc))
            rows.append(row)
        report['effect_graphs'][name] = rows
    report['behavioral_change'] = 'wind_debris dictionary binding intentionally selects a zero-event cloned rule; all original record bytes retained. New contextual effects use original IV motion/physical-size curves, 3.5–4-second lifetime, small cylinder emitters and explicit total configured spawn-rate 0.65 per effect.'
    report['gameplay'] = 'Not launched or tested; static structure and chosen source-derived parameters only.'
    return candidate, report, w


def main():
    global TEXTURES
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--resources-from', type=Path, required=True)
    parser.add_argument('--textures-dir', type=Path, required=True)
    parser.add_argument('--out', type=Path, required=True)
    args = parser.parse_args()
    TEXTURES = args.textures_dir.resolve()
    pins = json.loads(Path(__file__).with_name('texture-inputs.json').read_text())
    for name, expected in pins.items():
        if sha((TEXTURES / name).read_bytes()) != expected:
            raise ValueError('Texture input differs: ' + name)
    raw = args.resources_from.read_bytes()
    candidate, report, _ = build(raw)
    repeated, repeated_report, _ = build(raw)
    assert candidate == repeated and report == repeated_report
    assert sha(candidate) == 'd355ecd846ddd39032ff734cd0b83e899a328b7e9b6e313ae78da182136a120f'
    write_new(args.out / 'gta_core.wpfl', candidate)
    report.update(repeated_build_identical=True, result='PASS', sha256=sha(candidate))
    write_new(args.out / 'build-report.json', (json.dumps(report, indent=2) + '\n').encode())
    print('PASS: contextual-litter WPFL matches the287 release exactly.')


if __name__ == '__main__':
    main()
