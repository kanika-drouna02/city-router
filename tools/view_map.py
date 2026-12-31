"""Open a pan/zoom directions viewer from saved outputs. No API requests."""
import argparse
import json
from pathlib import Path
import sys
from live_traffic import StopLive, open_route, write_interactive_viewer


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    source = parser.add_mutually_exclusive_group(required=True)
    source.add_argument('--results', type=Path, help='Existing folder containing route.svg and directions.csv')
    source.add_argument('--latest', action='store_true', help='Use the newest completed live/replay run')
    parser.add_argument('--live-results', type=Path, default=Path('live-results'))
    parser.add_argument('--no-open', action='store_true')
    args = parser.parse_args()
    directory = args.results
    if args.latest:
        candidates = sorted(args.live_results.glob('*'), key=lambda p:p.stat().st_mtime, reverse=True)
        for candidate in candidates:
            manifest = candidate/'live-manifest.json'
            if not manifest.is_file() or not (candidate/'route/route.svg').is_file():
                continue
            try:
                metadata = json.loads(manifest.read_text(encoding='utf-8'))
            except (OSError, ValueError):
                continue
            if metadata.get('status') in ('PARTIAL_LIVE_COVERAGE', 'OFFLINE_HISTORICAL_REPLAY'):
                directory = candidate/'route'
                break
        if directory is None:
            raise StopLive('No completed traffic run found. Use --results expanded-results for an offline route.')
    file = write_interactive_viewer(directory)
    print('Interactive map:', file.resolve())
    print('Drag to pan; wheel or +/- to zoom; select a direction to inspect its junction. Zero API requests.')
    if not args.no_open:
        open_route(file)


if __name__ == '__main__':
    try:
        main()
    except (StopLive, OSError, ValueError, KeyError) as error:
        print('Stopped:', error, file=sys.stderr)
        sys.exit(1)
