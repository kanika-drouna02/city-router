"""Run the larger Jaipur map entirely offline and open its directions map."""
import argparse
import os
from pathlib import Path
import subprocess
import sys
from live_traffic import StopLive, compact_background, map_inputs, open_route, write_interactive_viewer


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--router', default='build-local/city-router.exe')
    parser.add_argument('--from', dest='start', default='26.8200,75.7800')
    parser.add_argument('--to', dest='goal', default='27.0250,75.8500')
    parser.add_argument('--out', default='expanded-results')
    parser.add_argument('--no-open', action='store_true')
    args = parser.parse_args()
    root = Path(__file__).resolve().parents[1]
    osm = root/'data/jaipur-expanded.osm'
    router = Path(args.router).resolve()
    if not osm.is_file() or not router.is_file():
        raise StopLive('Expanded map or router missing. Extract the complete update into the project folder.')
    map_inputs(osm)
    command = [str(router), '--osm', str(osm), '--nodes', 'all', '--profile', 'car', '--objective', 'time',
               '--from-latlon', args.start, '--to-latlon', args.goal, '--queries', '10', '--repeats', '5',
               '--seed', '42', '--out', args.out]
    child_env = {key: value for key, value in os.environ.items() if key.upper() != 'TOMTOM_API_KEY'}
    subprocess.run(command, check=True, env=child_env)
    directory = Path(args.out)
    summary = (directory/'summary.txt').read_text(encoding='utf-8')
    if 'Direction instructions:' not in summary:
        raise StopLive('The executable predates directions support. Use the tested v1.5 executable.')
    for name in ['route.svg', 'directions.svg']:
        compact_background(directory/name)
    print('Entirely offline: zero API requests. Background roads batched for the larger map.')
    viewer = write_interactive_viewer(directory)
    print('Interactive directions:', viewer.resolve())
    if not args.no_open:
        open_route(viewer)


if __name__ == '__main__':
    try:
        main()
    except (StopLive, OSError, ValueError, subprocess.CalledProcessError) as error:
        print('Stopped:', error, file=sys.stderr)
        sys.exit(1)
