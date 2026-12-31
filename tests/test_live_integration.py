"""Offline integration against the real C++ executable; never contacts TomTom.

Run: python tests/test_live_integration.py --router build-local/city-router.exe --osm data/jaipur.osm
"""
import argparse
import importlib.util
import json
import os
from pathlib import Path
import tempfile
from unittest import mock

module = Path(__file__).resolve().parents[1] / 'tools/live_traffic.py'
spec = importlib.util.spec_from_file_location('live', module)
live = importlib.util.module_from_spec(spec); spec.loader.exec_module(live)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--router', required=True)
    parser.add_argument('--osm', required=True)
    args = parser.parse_args()
    args.router = str(Path(args.router).resolve())
    args.osm = str(Path(args.osm).resolve())
    calls = []

    def fixture(target, key):
        calls.append((target['way_id'], target['segment'], target['direction']))
        xml = f'''<flowSegmentData><currentSpeed>8</currentSpeed><freeFlowSpeed>40</freeFlowSpeed>
        <confidence>0.99</confidence><roadClosure>false</roadClosure><coordinates>
        <coordinate><latitude>{target['from_lat']}</latitude><longitude>{target['from_lon']}</longitude></coordinate>
        <coordinate><latitude>{target['to_lat']}</latitude><longitude>{target['to_lon']}</longitude></coordinate>
        </coordinates></flowSegmentData>'''
        return 200, xml.encode()

    def forbidden(*args, **kwargs):
        raise AssertionError('Offline replay attempted credential, state or network access')

    with tempfile.TemporaryDirectory() as folder:
        folder = Path(folder)
        cli = live.parser().parse_args(['--router', args.router, '--osm', args.osm,
                    '--out', str(folder/'results'), '--max-requests', '3', '--second-pass', '--no-open'])
        state = folder/'state'
        # Fail immediately if any real HTTP or viewer launch is accidentally attempted.
        with mock.patch.object(live.http.client, 'HTTPSConnection', side_effect=forbidden), \
             mock.patch.object(live, 'open_route', side_effect=forbidden):
            first, manifest = live.run(cli, transport=fixture, key='OFFLINE-FIXTURE', state_directory=state)
            assert manifest['requests_this_run'] == 3 and len(calls) == 3
            assert len(set(calls)) == 3, 'A directed segment was sampled twice'
            assert [p['samples'] for p in manifest['passes']] == [2, 1]
            assert sum(p['network_attempts'] for p in manifest['passes']) == 3
            assert manifest['data_mode'] == 'TEST_FIXTURE_NOT_LIVE'
            assert (first/'comparison.svg').exists() and (first/'comparison.csv').exists()
            assert 'TEST FIXTURE - NOT LIVE' in (first/'comparison.svg').read_text()
            assert (first/'route/coverage_summary.csv').exists()
            assert Path(manifest['viewer_html']).is_file()
            assert (first/'route/directions.html').is_file()
            assert 'TEST FIXTURE - NOT LIVE' in (first/'route/directions.html').read_text()
            assert manifest['directions']['available'] and not manifest['directions']['live_location']
            direction_rows=live.read_csv(first/'route/directions.csv')
            assert direction_rows[-1]['kind']=='ARRIVE'
            edge_rows=live.read_csv(first/'route/route_edges.csv')
            assert abs(sum(float(row['distance_m']) for row in direction_rows)-sum(float(row['length_m']) for row in edge_rows))<1e-5
            assert abs(sum(float(row['modeled_time_s']) for row in direction_rows)-sum(float(row['travel_time_s']) for row in edge_rows))<1e-5
            svg=live.ET.parse(first/'route/directions.svg').getroot()
            for identity in ['route-coverage-layer','tomtom-marker-layer','maneuver-marker-layer','directions-layer']:
                assert svg.find(".//*[@id='"+identity+"']") is not None
            rows = manifest['comparison']['rows']
            if rows[1]['traversable']:
                assert rows[2]['modeled_time_s'] <= rows[1]['modeled_time_s'] + .01
            second, cached = live.run(cli, transport=fixture, key='OFFLINE-FIXTURE', state_directory=state)
            assert len(calls) == 3 and cached['requests_this_run'] == 0
            assert (first/'route/route_edges.csv').read_bytes() == (second/'route/route_edges.csv').read_bytes()
            state_before = (state/'usage.json').read_bytes()
            cli.replay = str(first)
            with mock.patch.object(live, 'observation', side_effect=forbidden), \
                 mock.patch.object(live.getpass, 'getpass', side_effect=forbidden), \
                 mock.patch.object(live, 'exclusive_lock', side_effect=forbidden):
                saved_cwd=Path.cwd();saved_osm=cli.osm
                try:
                    os.chdir(Path(args.osm).parent.parent);cli.osm=None
                    replay, reproduced = live.run(cli, transport=forbidden, state_directory=state)
                finally:
                    os.chdir(saved_cwd);cli.osm=saved_osm
                assert reproduced['requests_this_run'] == 0 and reproduced['route_reproduced']
                assert Path(reproduced['viewer_html']).is_file()
                assert (state/'usage.json').read_bytes() == state_before
                assert (first/'route/route_edges.csv').read_bytes() == (replay/'route/route_edges.csv').read_bytes()
                assert (first/'route/directions.csv').read_bytes() == (replay/'route/directions.csv').read_bytes()
                assert 'OFFLINE HISTORICAL SNAPSHOT' in (replay/'route/route.svg').read_text()
                # Accidental CSV edits must stop replay before running the router.
                traffic = first/'live-traffic.csv'
                original = traffic.read_bytes(); traffic.write_bytes(original + b'\n')
                with mock.patch.object(live.subprocess, 'run', side_effect=forbidden):
                    try:
                        live.run(cli, transport=forbidden)
                        raise AssertionError('Modified snapshot was accepted')
                    except live.StopLive as error:
                        assert 'Frozen snapshot changed' in str(error)
                traffic.write_bytes(original)

            # HTTP 429 during pass 2 must stop; never loop beyond the common cap.
            cli.replay = None
            failed_calls = []
            def quota_on_second_pass(target, key):
                failed_calls.append(1)
                return fixture(target, key) if len(failed_calls) <= 2 else (429, b'')
            quota_state = folder/'quota-state'
            try:
                live.run(cli, transport=quota_on_second_pass, key='OFFLINE-FIXTURE', state_directory=quota_state)
                raise AssertionError('Quota failure did not stop')
            except live.StopLive as error:
                assert '429' in str(error)
            assert len(failed_calls) == 3
            ledger = json.loads((quota_state/'usage.json').read_text())
            assert ledger['quota_blocked'] and ledger['month_count'] == 3
    print('PASS: Full-network C++ integration; turn directions, traffic-colored direction SVG, shared two-pass cap, cache, offline replay, integrity, comparison, 429 stop. Zero real HTTP.')


if __name__ == '__main__':
    main()
