#!/usr/bin/env python3
"""Drive datumforge-mcp over stdio: rectangle -> extrude -> cut -> measure -> save -> close.

Uses marked disposable roots only; the server is given a test recovery root.
"""
import json
import os
import subprocess
import sys
import tempfile
from pathlib import Path

server = sys.argv[1]
temp = Path(tempfile.gettempdir()).resolve()
with tempfile.TemporaryDirectory(prefix='cad-mcp-root-', dir=temp) as root, \
        tempfile.TemporaryDirectory(prefix='cad-mcp-files-', dir=temp) as files:
    for folder in (root, files):
        Path(folder, '.cad-test-root').write_text('disposable\n')
    def launch():
        return subprocess.Popen([server, '--recovery-root', root], stdin=subprocess.PIPE,
                                stdout=subprocess.PIPE, text=True, env=dict(os.environ))

    proc = launch()
    next_id = 0

    def rpc(method, params=None, notify=False):
        global next_id
        message = {'jsonrpc': '2.0', 'method': method}
        if params is not None:
            message['params'] = params
        if not notify:
            next_id += 1
            message['id'] = next_id
        proc.stdin.write(json.dumps(message) + '\n')
        proc.stdin.flush()
        if notify:
            return None
        reply = json.loads(proc.stdout.readline())
        assert reply['jsonrpc'] == '2.0' and reply['id'] == next_id, reply
        return reply

    def call(name, arguments=None, fails=False):
        result = rpc('tools/call', {'name': name, 'arguments': arguments or {}})['result']
        body = result['content'][0]['text']
        assert result['isError'] == fails, (name, body)
        return body if fails else json.loads(body)

    def close(a, b, tolerance=1e-6):
        return abs(a - b) <= tolerance

    try:
        hello = rpc('initialize', {'protocolVersion': '2025-06-18', 'capabilities': {},
                                   'clientInfo': {'name': 'slice1-test', 'version': '0'}})['result']
        assert hello['protocolVersion'] == '2025-06-18' and 'tools' in hello['capabilities'], hello
        assert 'close_project' in hello['instructions'], hello
        rpc('notifications/initialized', notify=True)
        assert rpc('ping')['result'] == {}
        names = [t['name'] for t in rpc('tools/list')['result']['tools']]
        assert names == ['new_part', 'open_project', 'sketch_rectangle', 'extrude', 'measure', 'get_model',
                         'save_project', 'close_project'], names
        assert rpc('nope')['error']['code'] == -32601
        assert rpc('tools/call', {'name': 'nope'})['error']['code'] == -32602

        # Tools refuse to work before a part exists, and report why.
        assert 'new_part' in call('measure', fails=True)
        assert call('close_project')['closed'] is False
        assert call('new_part', {'name': 'Plate'})['replaced_open_project'] is False
        assert call('measure')['has_solid'] is False

        outer = call('sketch_rectangle', {'x1_mm': 0, 'y1_mm': 0, 'x2_mm': 80, 'y2_mm': 50})
        assert outer['width_mm'] == 80 and outer['height_mm'] == 50, outer
        base = call('extrude', {'sketch_id': outer['sketch_id'], 'depth_mm': 10})
        assert base['operation'] == 'NewBody' and close(base['result']['volume_mm3'], 40000), base

        pocket = call('sketch_rectangle', {'x1_mm': 20, 'y1_mm': 20, 'x2_mm': 40, 'y2_mm': 40})
        cut = call('extrude', {'sketch_id': pocket['sketch_id'], 'depth_mm': 10,
                               'operation': 'Cut'})
        assert close(cut['result']['volume_mm3'], 36000), cut

        measured = call('measure')
        assert measured['solid_count'] == 1 and close(measured['volume_mm3'], 36000), measured
        assert all(close(a, b) for a, b in zip(measured['bounding_box_min_mm'], [0, 0, 0]))
        assert all(close(a, b) for a, b in zip(measured['bounding_box_max_mm'], [80, 50, 10]))

        # Invalid requests are rejected by the worker and leave the model unchanged.
        before = call('get_model')
        call('extrude', {'sketch_id': 'missing', 'depth_mm': 5}, fails=True)
        call('extrude', {'sketch_id': outer['sketch_id'], 'depth_mm': -1}, fails=True)
        call('sketch_rectangle', {'x1_mm': 0, 'y1_mm': 0, 'x2_mm': 0, 'y2_mm': 5}, fails=True)
        model = call('get_model')
        assert model == before, (before, model)
        assert [s['sketch_id'] for s in model['sketches']] == [outer['sketch_id'],
                                                              pocket['sketch_id']]
        assert [f['feature_id'] for f in model['features']] == [base['feature_id'],
                                                               cut['feature_id']]
        assert model['features'][1]['operation'] == 'Cut' and model['has_unsaved_changes']
        assert close(call('measure')['volume_mm3'], 36000)

        call('save_project', {'path': 'relative.cadproj'}, fails=True)
        saved = call('save_project', {'path': str(Path(files, 'plate'))})
        assert saved['path'].endswith('plate.cadproj') and Path(saved['path']).stat().st_size > 0
        assert saved['locked_by_this_server'] is True
        assert call('get_model')['has_unsaved_changes'] is False

        # While this server holds the saved project, a second writer is refused, as the
        # desktop is. Closing releases the lock and the same file then opens.
        other = launch()
        first, proc = proc, other
        try:
            assert 'already open' in call('open_project', {'path': saved['path']}, fails=True)
            proc = first
            closed = call('close_project')
            assert closed == {'closed': True, 'saved_path': saved['path'],
                              'unsaved_changes_kept_for_recovery': False}, closed
            assert 'new_part' in call('measure', fails=True)
            assert call('close_project')['closed'] is False
            proc = other
            assert call('open_project', {'path': saved['path']})['name'] == 'Plate'
            assert close(call('measure')['volume_mm3'], 36000)
            assert call('close_project')['closed'] is True
        finally:
            other.stdin.close()
            assert other.wait(timeout=30) == 0
            proc = first
    finally:
        proc.stdin.close()
        code = proc.wait(timeout=30)
    assert code == 0, code

    # A fresh server and worker reopen the saved file and rebuild the same solid.
    proc = launch()
    try:
        call('open_project', {'path': str(Path(files, 'missing.cadproj'))}, fails=True)
        reopened = call('open_project', {'path': saved['path']})
        assert reopened['name'] == 'Plate' and reopened['has_unsaved_changes'] is False, reopened
        assert [f['feature_id'] for f in reopened['features']] == [base['feature_id'],
                                                                  cut['feature_id']]
        assert close(call('measure')['volume_mm3'], 36000)
    finally:
        proc.stdin.close()
        code = proc.wait(timeout=30)
    assert code == 0, code
print('Pass: MCP slice 1 built, measured and saved a part through the worker')
