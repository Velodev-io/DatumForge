#!/usr/bin/env python3
"""Validate CM coverage/evidence and preserve the previously deferred release gates."""
import argparse
import hashlib
import json
from pathlib import Path
ROOT = Path(__file__).resolve().parents[1]
p = argparse.ArgumentParser(description=__doc__)
p.add_argument('--sources', type=Path, help='Optional original PDF directory; never needed by product tests')
a = p.parse_args()
coverage = json.loads((ROOT/'docs/research/core-modeling-coverage.json').read_text())
auth = json.loads((ROOT/'docs/decisions/implementation-scope.json').read_text())
assert auth['core_modeling_authorization']['milestones'] == [f'CM{i}' for i in range(10)]
assert (auth['stop_before_module'], auth['stop_before_task']) in [(11, '11.1a'), (12, '12.1a'), (13, '13.1a')]
assert max(auth['authorized_modules']) in (10, 11, 12)
BASES = {'Course text', 'Course figure', 'Course text on pages not previously cited',
         'Course text in another tutorial', 'Roadmap extension', 'Course review questions only',
         'Course mention only'}
assert (ROOT/'docs/testing/core-modeling-cm0-a-reconciliation.md').is_file()
seen = set()
for row in coverage['entries']:
    assert row['id'] not in seen, row['id']
    seen.add(row['id'])
    assert row['milestone'] in {f'CM{i}' for i in range(1,10)}, row
    assert row['tasks'] == [row['milestone']+'.'+c for c in 'abcde'], row
    source = coverage['sources'][row['source']]
    assert row['pages'] and all(isinstance(n,int) and 1 <= n <= source['pages'] for n in row['pages']), row
    assert row['analytical_fixture'] and row['native_workflow'], row
    assert row['status'] in {'Not run','In progress','Blocked','Pass','Fail'}, row
    if row['status'] == 'Pass':
        assert row.get('acceptance_scope') and row['evidence'], row
    for item in row['evidence']:
        target=(ROOT/item).resolve()
        assert target.is_relative_to(ROOT) and target.is_file(), item
    # CM0.a reconciliation (2026-12-11): each row records its source basis, a
    # source-stated restriction or an explicit none, and a status reason.
    rec = row['reconciliation']
    assert rec['date'] and rec['note'] and rec['status_basis'].startswith(row['status']), row['id']
    assert rec['source_basis'] in BASES, row['id']
    assert set(rec['found_pages']) <= set(row['pages']), row['id']
    if rec['source_basis'] in {'Course text', 'Course figure', 'Course text on pages not previously cited'}:
        assert rec['found_pages'], row['id']
    for doc, pages in rec.get('other_source_pages', {}).items():
        assert doc != row['source'] and pages, row['id']
        assert all(1 <= n <= coverage['sources'][doc]['pages'] for n in pages), row['id']
    assert row['restriction'], row['id']
    assert not row['restriction'].startswith(('Supported subset', 'R1:', 'CM9/R2')), row['id']
    if row['category'] in {'Relations', 'Spatial relations'}:
        assert row.get('required_operand_cases'), row['id']
    if row['status'] == 'Blocked':
        assert row.get('blocker'), row['id']
    assert not row.get('native_verification_status', '').startswith('Not run: native datum/support controls remain'), row['id']
# CM0.a decision (2026-12-11): every proposed course option was added as a row, and each
# added row carries that decision.
rows = {row['id']: row for row in coverage['entries']}
proposals = json.loads((ROOT/'docs/testing/artifacts/core-modeling/cm0-a-reconciliation-20261211/'
                        'proposed-register-additions.json').read_text())
assert proposals['decision']['outcome'].startswith('Add all'), proposals['decision']
for item in proposals['proposals']:
    added = rows[item['row']]
    assert added['milestone'] == item['milestone'] and added['status'] == item['row_status'], item
    assert 'user\'s decision' in added['reconciliation']['note'], item['row']
    assert added['implementation_status'], item['row']
assert len({item['row'] for item in proposals['proposals']}) == len(proposals['proposals'])
if a.sources:
    for row in coverage['sources'].values():
        path=a.sources/row['file']
        assert hashlib.sha256(path.read_bytes()).hexdigest() == row['sha256'], path
status = json.loads((ROOT/'docs/testing/task-status.json').read_text())
for key in ['6.1b','6.4c','7.4c']:
    assert status[key]['status'] == 'Blocked', key
baseline = json.loads((ROOT/'docs/testing/artifacts/module-10/deferred-gates.json').read_text())
for key in ['6.1b','6.4c','7.4c']:
    assert status[key] == baseline[key], 'Previously deferred gate changed: '+key
print(f'Pass: {len(seen)} CM requirements with page/task/fixture mappings; source/evidence bounds, {len(proposals["proposals"])} decided CM0.a additions and preserved deferred gates')
