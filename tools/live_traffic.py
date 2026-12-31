"""Optional TomTom -> frozen C++ scenario bridge. Python standard library only."""
import argparse
import contextlib
import copy
import csv
import datetime as dt
import getpass
import hashlib
import http.client
import json
import math
import os
from pathlib import Path
import ssl
import subprocess
import sys
import urllib.parse
import webbrowser
import xml.etree.ElementTree as ET

PINNED_MAP = '80759fc25fce81601eaac5c01522b223e6f5d6de186f4d8834bd37382b773f37'
EXPANDED_MAP = 'ccbbed8894a6345c35cb26faa7bf5366d83fe413da166d88d20634e050b5c131'
MAP_SNAPSHOTS = {
    PINNED_MAP: dict(name='Jaipur central', filename='jaipur.osm',
                    restrictions_sha256='6ae9529caccbb129fec90883900360614c6ae1791b36739d5cf02101918cb160'),
    EXPANDED_MAP: dict(name='Jaipur and outskirts', filename='jaipur-expanded.osm', restrictions_sha256=None),
}

DAILY_LIMIT, MONTHLY_LIMIT, CACHE_SECONDS = 50, 1000, 300


class StopLive(Exception):
    pass


def utcnow():
    return dt.datetime.now(dt.timezone.utc)


def atomic_json(path, value):
    temporary = path.with_suffix(path.suffix + '.tmp')
    temporary.write_text(json.dumps(value, indent=2, allow_nan=False), encoding='utf-8')
    os.replace(temporary, path)


def normalize_ledger(ledger, now):
    try:
        month = dt.datetime.strptime(ledger['month'], '%Y-%m')
        day = dt.date.fromisoformat(ledger['day'])
        assert ledger['version'] == 1
        assert type(ledger['month_count']) is int and ledger['month_count'] >= 0
        assert type(ledger['day_count']) is int and ledger['day_count'] >= 0
        assert type(ledger['quota_blocked']) is bool
        assert month.strftime('%Y-%m') <= now.strftime('%Y-%m') and day <= now.date()
    except (KeyError, ValueError, TypeError, AssertionError):
        raise StopLive('Invalid/future usage ledger; refusing network access.') from None
    if ledger['month'] != now.strftime('%Y-%m'):
        ledger.update(month=now.strftime('%Y-%m'), month_count=0, quota_blocked=False)
    if ledger['day'] != now.date().isoformat():
        ledger.update(day=now.date().isoformat(), day_count=0)


def new_ledger(now):
    return dict(version=1, month=now.strftime('%Y-%m'), month_count=0,
                day=now.date().isoformat(), day_count=0, quota_blocked=False)


def reserve(ledger, path, now):
    normalize_ledger(ledger, now)
    if ledger['quota_blocked']:
        raise StopLive('Provider quota previously rejected a request this month. No retry.')
    if ledger['day_count'] >= DAILY_LIMIT or ledger['month_count'] >= MONTHLY_LIMIT:
        raise StopLive('Local free-use budget exhausted. No request sent.')
    ledger['day_count'] += 1
    ledger['month_count'] += 1
    atomic_json(path, ledger)  # Persist before sending, including failures/timeouts.


@contextlib.contextmanager
def exclusive_lock(path):
    with path.open('a+b') as stream:
        stream.seek(0, os.SEEK_END)
        if stream.tell() == 0:
            stream.write(b'\0'); stream.flush()
        stream.seek(0)
        try:
            if os.name == 'nt':
                import msvcrt
                msvcrt.locking(stream.fileno(), msvcrt.LK_NBLCK, 1)
            else:
                import fcntl
                fcntl.flock(stream, fcntl.LOCK_EX | fcntl.LOCK_NB)
        except OSError:
            raise StopLive('Another live fetch is running. No concurrent requests allowed.') from None
        try:
            yield
        finally:
            stream.seek(0)
            if os.name == 'nt':
                msvcrt.locking(stream.fileno(), msvcrt.LK_UNLCK, 1)
            else:
                fcntl.flock(stream, fcntl.LOCK_UN)


def validate_flow(flow):
    try:
        clean = {key: float(flow[key]) for key in ('currentSpeed', 'freeFlowSpeed', 'confidence')}
        assert all(math.isfinite(value) for value in clean.values())
        assert 0 <= clean['currentSpeed'] <= 300 and 0 < clean['freeFlowSpeed'] <= 300
        assert 0 <= clean['confidence'] <= 1 and type(flow['roadClosure']) is bool
        clean['roadClosure'] = flow['roadClosure']
        clean['coordinates'] = [(float(lat), float(lon)) for lat, lon in flow['coordinates']]
        assert 2 <= len(clean['coordinates']) <= 10000
        assert all(math.isfinite(lat) and math.isfinite(lon) and -90 <= lat <= 90 and -180 <= lon <= 180
                   for lat, lon in clean['coordinates'])
        return clean
    except (KeyError, TypeError, ValueError, AssertionError):
        raise StopLive('Missing/invalid provider flow fields.') from None


def parse_flow(body):
    if len(body) > 2 * 1024 * 1024:
        raise StopLive('Provider response too large.')
    try:
        text = body.decode('utf-8')
        if '<!DOCTYPE' in text.upper() or '<!ENTITY' in text.upper():
            raise ValueError('DTD')
        root = ET.fromstring(text)
        assert root.tag == 'flowSegmentData'
        closed = root.findtext('roadClosure')
        assert closed in ('true', 'false')
        return validate_flow(dict(currentSpeed=root.findtext('currentSpeed'), freeFlowSpeed=root.findtext('freeFlowSpeed'),
                                  confidence=root.findtext('confidence'), roadClosure=closed == 'true',
                                  coordinates=[(p.findtext('latitude'), p.findtext('longitude'))
                                               for p in root.findall('coordinates/coordinate')]))
    except (ET.ParseError, UnicodeError, ValueError, AssertionError):
        raise StopLive('Invalid provider XML; no data applied.') from None


def http_flow(target, key):
    context = ssl.create_default_context()
    context.minimum_version = ssl.TLSVersion.TLSv1_2
    connection = http.client.HTTPSConnection('api.tomtom.com', timeout=15, context=context)
    try:
        query = urllib.parse.urlencode(dict(unit='kmph', point=f"{target['latitude']:.7f},{target['longitude']:.7f}", key=key))
        connection.request('GET', '/traffic/services/4/flowSegmentData/absolute/22/xml?' + query,
                           headers={'Accept': 'application/xml', 'Accept-Encoding': 'identity'})
        response = connection.getresponse()  # No redirects, automatic retries or alternate endpoints.
        if response.status != 200:
            return response.status, b''
        body = response.read(2 * 1024 * 1024 + 1)
        return response.status, body
    except (OSError, http.client.HTTPException):
        return 0, b''  # Never expose exceptions containing a key-bearing URL.
    finally:
        connection.close()


def observation(target, key, cache, ledger, ledger_path, transport=http_flow, now=None, budget=None):
    now = now or utcnow()
    mode = 'LIVE_NETWORK' if transport is http_flow else 'TEST_FIXTURE_NOT_LIVE'
    identity = f"v4|absolute|22|kmph|{target['latitude']:.7f},{target['longitude']:.7f}"
    cache_id = hashlib.sha256(identity.encode()).hexdigest()  # Does not include credentials.
    path = cache / (cache_id + '.json')
    if path.exists():
        try:
            record = json.loads(path.read_text(encoding='utf-8'))
            age = (now - dt.datetime.fromisoformat(record['fetched_utc'])).total_seconds()
            if record['cache_id'] == cache_id and record.get('data_mode') == mode and 0 <= age <= CACHE_SECONDS:
                return dict(source='CACHED_RECENT', fetched_utc=record['fetched_utc'], flow=validate_flow(record['flow']))
        except (ValueError, KeyError, TypeError, StopLive):
            pass
    if budget is not None and budget['used'] >= budget['limit']:
        raise StopLive('Per-run request budget exhausted. No request sent.')
    reserve(ledger, ledger_path, now)
    if budget is not None:
        budget['used'] += 1
    status, body = transport(target, key)
    if status == 429:
        ledger['quota_blocked'] = True; atomic_json(ledger_path, ledger)
        raise StopLive('HTTP 429: provider quota reached. Stopped; no retries.')
    if status in (401, 403):
        raise StopLive('Authentication/product access rejected. Stopped; no retries.')
    if status != 200:
        raise StopLive(f'HTTP/network failure {status}. Stopped; no retries.')
    flow = parse_flow(body)
    record = dict(cache_id=cache_id, fetched_utc=now.isoformat(), data_mode=mode, flow=flow)
    atomic_json(path, record)  # Whitelisted fields only; never response error bodies or keys.
    return dict(source='FETCHED_NOW', fetched_utc=record['fetched_utc'], flow=flow)


def spatial_match(target, flow):
    factor, cosine = 111195., math.cos(math.radians(target['latitude']))
    dx = (target['to_lon'] - target['from_lon']) * factor * cosine
    dy = (target['to_lat'] - target['from_lat']) * factor
    length = math.hypot(dx, dy)
    if length < 30:
        return dict(accepted=False, status='SEGMENT_TOO_SHORT', distance_m=0, alignment=0)
    best, alignment = math.inf, -1.
    for a, b in zip(flow['coordinates'], flow['coordinates'][1:]):
        ax, ay = (a[1] - target['longitude']) * factor * cosine, (a[0] - target['latitude']) * factor
        vx, vy = (b[1] - a[1]) * factor * cosine, (b[0] - a[0]) * factor
        denominator = vx * vx + vy * vy
        if denominator <= 0:
            continue
        t = max(0., min(1., -(ax * vx + ay * vy) / denominator))
        distance = math.hypot(ax + t * vx, ay + t * vy)
        if distance < best:
            best, alignment = distance, (dx * vx + dy * vy) / (length * math.sqrt(denominator))
    status = ('LOW_CONFIDENCE' if flow['confidence'] < .8 else
              'GEOMETRY_MISMATCH' if best > 10 else
              'DIRECTION_MISMATCH_OR_UNVERIFIED' if alignment < .9 else
              'ZERO_SPEED_NOT_A_CLOSURE' if not flow['roadClosure'] and flow['currentSpeed'] <= 0 else
              'APPROXIMATE_GEOMETRY_MATCH')
    return dict(accepted=status == 'APPROXIMATE_GEOMETRY_MATCH', status=status,
                distance_m=best if math.isfinite(best) else None, alignment=alignment)


def iter_csv(path):
    with path.open(encoding='utf-8-sig', newline='') as stream:
        yield from csv.DictReader(stream)


def read_csv(path):
    return list(iter_csv(path))


def write_csv(path, fields, rows):
    with path.open('w', encoding='utf-8', newline='') as stream:
        writer = csv.DictWriter(stream, fieldnames=fields); writer.writeheader(); writer.writerows(rows)


COVERAGE_COLORS = {'TOMTOM_FRESH': '#38bdf8', 'TOMTOM_CACHED': '#c084fc', 'TOMTOM_CAPPED_TO_MODEL': '#fb923c', 'BASELINE_ESTIMATE': '#ffe34d', 'TOMTOM_CLOSURE': '#f87171'}
SVG_NS = 'http://www.w3.org/2000/svg'


def coverage_overlay(destination, baseline, audits, fixture=False, replay=False, markers=True):
    """Color actual directed route arcs, not every segment of the queried road."""
    ET.register_namespace('', SVG_NS)
    tag = lambda name: '{' + SVG_NS + '}' + name
    svg = destination / 'route.svg'
    root = ET.parse(svg).getroot()
    base_root = ET.parse(baseline / 'route.svg').getroot()
    nodes, base_nodes = read_csv(destination / 'route.csv'), read_csv(baseline / 'route.csv')
    edges = read_csv(destination / 'route_edges.csv')
    observed = {(a['way_id'], a['segment'], a['direction']): a for a in audits
                if a.get('accepted') in (True, 'True', 'true', '1') and a.get('status') == 'APPROXIMATE_GEOMETRY_MATCH'}

    def route_points(document, records):
        line = document.find(".//*[@id='route-path']")
        if line is None:
            if records:
                raise StopLive('SVG route geometry missing; coverage not guessed.')
            return []
        points = [tuple(map(float, p.split(','))) for p in line.get('points', '').split()]
        if len(points) != len(records):
            raise StopLive('Route CSV/SVG count mismatch; coverage not guessed.')
        return points

    points = route_points(root, nodes)
    base_points = route_points(base_root, base_nodes)
    if root.get('viewBox') != base_root.get('viewBox') or len(edges) != max(0, len(nodes) - 1):
        raise StopLive('Route map/csv mismatch; coverage not guessed.')
    positions = {node['osm_node_id']: point for node, point in zip(base_nodes, base_points)}
    for node, point in zip(nodes, points):
        prior = positions.get(node['osm_node_id'])
        if prior and math.dist(prior, point) > .02:
            raise StopLive('Map transforms differ; refusing misplaced coverage overlay.')
    route_layer = root.find(".//*[@id='route-layer']")
    details, counts, lengths = [], {}, {}
    marker_layer = ET.Element(tag('g'), {'id': 'tomtom-marker-layer', 'opacity': '0.5',
                                         'pointer-events': 'none'})
    colored = ET.Element(tag('g'), {'id': 'route-coverage-layer', 'fill': 'none', 'stroke-width': '1'})
    for index, edge in enumerate(edges):
        if edge['from_osm_node'] != nodes[index]['osm_node_id'] or edge['to_osm_node'] != nodes[index + 1]['osm_node_id']:
            raise StopLive('Directed route continuity mismatch.')
        identity = (edge['way_id'], edge['segment'], 'forward' if edge['forward'] == '1' else 'backward')
        sample = observed.get(identity)
        category = 'BASELINE_ESTIMATE'
        requested, fetched, retrieval = '', '', ''
        if sample:
            if sample['reported_road_closure'] in (True, 'True', 'true', '1'):
                raise StopLive('A provider-closed directed arc appears on the route.')
            requested = float(sample['reported_speed_kph'])
            effective = float(edge['effective_speed_kph'])
            fetched, retrieval = sample['fetched_utc'], sample['retrieval']
            if effective < requested - 1e-6:
                category = 'TOMTOM_CAPPED_TO_MODEL'
            elif abs(effective - requested) > 1e-6:
                raise StopLive('Applied speed does not match observation or model cap.')
            elif retrieval == 'FETCHED_NOW':
                category = 'TOMTOM_FRESH'
            elif retrieval == 'CACHED_RECENT':
                category = 'TOMTOM_CACHED'
            else:
                raise StopLive('Unknown retrieval provenance; not labelled as live.')
        length = float(edge['length_m'])
        counts[category] = counts.get(category, 0) + 1
        lengths[category] = lengths.get(category, 0.) + length
        detail = dict(step=index, way_id=identity[0], segment=identity[1], direction=identity[2],
                      from_osm_node=edge['from_osm_node'], to_osm_node=edge['to_osm_node'], length_m=length,
                      source=category, retrieval=retrieval, fetched_utc=fetched,
                      provider_observation_utc='NOT_SUPPLIED' if sample else '', reported_speed_kph=requested,
                      effective_speed_kph=edge['effective_speed_kph'], base_speed_kph=edge['base_speed_kph'],
                      data_mode='TEST_FIXTURE_NOT_LIVE' if fixture else ('OFFLINE_HISTORICAL_REPLAY' if replay else 'LIVE_NETWORK_OR_RECENT_CACHE'))
        details.append(detail)
        a, b = points[index], points[index + 1]
        if sample and markers:
            ET.SubElement(marker_layer, tag('circle'), {
                'cx': str((a[0] + b[0]) / 2), 'cy': str((a[1] + b[1]) / 2),
                'r': '5', 'fill': COVERAGE_COLORS[category], 'stroke': 'none'})
        path = ET.SubElement(colored, tag('path'), {'d': f'M {a[0]} {a[1]} L {b[0]} {b[1]}',
                            'stroke': COVERAGE_COLORS[category], 'stroke-width': '2' if sample else '1', 'vector-effect': 'non-scaling-stroke',
                            'data-source': category, 'data-way': identity[0], 'data-segment': identity[1],
                            'data-direction': identity[2]})
        ET.SubElement(path, tag('title')).text = (f"{category} | way {identity[0]}, segment {identity[1]}, {identity[2]} | "
            f"effective {edge['effective_speed_kph']} km/h | reported {requested or 'none'} | {retrieval or 'no observation'} | retrieved {fetched or 'not observed'}")
    if route_layer is not None:
        root.insert(list(root).index(route_layer), marker_layer)
        route_layer.append(colored)  # Above the original thin route; endpoint dots stay on top.

    # Traffic colors and optional tiny markers stay on the selected route.
    # Replace the original yellow-only legend; retain both provider attributions.
    for group in list(root):
        if any(child.tag == tag('text') and child.get('y') == '1014' and child.text in ('Fastest route', 'Shortest route') for child in group):
            root.remove(group)
    legend = ET.SubElement(root, tag('g'), {'id': 'coverage-legend', 'font-family': 'sans-serif', 'font-size': '14', 'fill': 'white'})
    labels = [('TOMTOM_FRESH', 'TomTom newly fetched', 48, 1007), ('TOMTOM_CACHED', 'TomTom recent cache', 350, 1007),
              ('BASELINE_ESTIMATE', 'Baseline estimate', 680, 1007), ('TOMTOM_CAPPED_TO_MODEL', 'TomTom capped to model', 48, 1033)]
    for category, label, x, y in labels:
        if replay:
            label = label.replace('newly fetched', 'fetched in saved run').replace('recent cache', 'cached in saved run')
        attrs = {'d': f'M {x} {y-4} L {x+30} {y-4}', 'stroke': COVERAGE_COLORS[category], 'stroke-width': '2'}
        ET.SubElement(legend, tag('path'), attrs)
        ET.SubElement(legend, tag('text'), {'x': str(x+40), 'y': str(y)}).text = label
    ET.SubElement(legend, tag('text'), {'x': '680', 'y': '1033', 'fill': '#a2b0c4'}).text = 'Gray: other road geometry'
    total = sum(lengths.values())
    observed_length = total - lengths.get('BASELINE_ESTIMATE', 0)
    by_retrieval = {'FETCHED_NOW': 0., 'CACHED_RECENT': 0., 'BASELINE_ESTIMATE': 0.}
    for detail in details:
        by_retrieval[detail['retrieval'] or 'BASELINE_ESTIMATE'] += detail['length_m']
    breakdown = [dict(source=source, length_m=length, percent=100*length/total if total else 0.)
                 for source, length in by_retrieval.items()]
    note = (f"Route distance: fetched {breakdown[0]['percent']:.1f}% | cached {breakdown[1]['percent']:.1f}% | "
            f"estimated {breakdown[2]['percent']:.1f}% (TomTom shares include model caps)")
    if replay: note = 'OFFLINE HISTORICAL SNAPSHOT | ' + note
    if fixture: note = 'TEST FIXTURE - NOT LIVE | ' + note
    ET.SubElement(legend, tag('text'), {'x': '48', 'y': '1089', 'font-size': '11'}).text = note
    root.find(".//*[@id='map-description']").text = (('OFFLINE HISTORICAL SNAPSHOT. ' if replay else '') + 'Selected route colored by provenance. Blue newly retrieved TomTom; purple recent cache; '
        'orange model-capped TomTom input; yellow baseline estimate. Spatial matching is approximate; measurement time unavailable.')
    ET.ElementTree(root).write(svg, encoding='utf-8', xml_declaration=True)
    fields = ['step', 'way_id', 'segment', 'direction', 'from_osm_node', 'to_osm_node', 'length_m', 'source', 'retrieval',
              'fetched_utc', 'provider_observation_utc', 'reported_speed_kph', 'effective_speed_kph', 'base_speed_kph', 'data_mode']
    write_csv(destination / 'route_coverage.csv', fields, details)
    write_csv(destination / 'coverage_summary.csv', ['source', 'length_m', 'percent'], breakdown)
    return dict(route_segments=counts, route_length_m_by_source=lengths, route_total_length_m=total,
                route_tomtom_informed_length_m=observed_length, distance_by_retrieval=breakdown,
                route_coverage_csv=str(destination/'route_coverage.csv'))



def open_route(svg):
    """Called only after successful final output; mock this in tests."""
    if os.name == 'nt':
        os.startfile(str(svg.resolve()))
        return True
    return bool(webbrowser.open(svg.resolve().as_uri()))


def select_targets(directory, maximum, exclude=(), allow_empty=False):
    nodes = {p['osm_node_id']: p for p in read_csv(directory / 'route.csv')}
    route_edges = read_csv(directory/'route_edges.csv')
    route_segments = {(e['way_id'], e['segment']) for e in route_edges}
    directions, total_arcs = set(), 0
    for arc in iter_csv(directory/'scenario_edges.csv'):
        total_arcs += 1
        if (arc['way_id'], arc['segment']) in route_segments:
            directions.add((arc['way_id'], arc['segment'], arc['direction']))
    eligible, seen = [], set()
    for edge in route_edges:
        direction = 'forward' if edge['forward'] == '1' else 'backward'
        reverse = 'backward' if direction == 'forward' else 'forward'
        identity = (edge['way_id'], edge['segment'], direction)
        if identity in exclude or identity in seen or (identity[0], identity[1], reverse) in directions or float(edge['length_m']) < 30:
            continue
        seen.add(identity)
        a, b = nodes[edge['from_osm_node']], nodes[edge['to_osm_node']]
        lat1, lon1, lat2, lon2 = float(a['latitude']), float(a['longitude']), float(b['latitude']), float(b['longitude'])
        eligible.append(dict(way_id=identity[0], segment=identity[1], direction=direction,
                             latitude=(lat1 + lat2) / 2, longitude=(lon1 + lon2) / 2,
                             from_lat=lat1, from_lon=lon1, to_lat=lat2, to_lon=lon2))
    count = min(maximum, len(eligible))
    if not count and allow_empty:
        return [], total_arcs
    if not count:
        raise StopLive('No suitable one-way route segments; no network request made.')
    return [eligible[math.floor((i + .5) * len(eligible) / count)] for i in range(count)], total_arcs


def sha256(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def comparison(directory, baseline, destination, coverage, replay=False, fixture=False):
    """Compare geometry; evaluate both paths under the same frozen scenario."""
    tag = lambda name: '{' + SVG_NS + '}' + name
    old = read_csv(baseline / 'route_edges.csv')
    new = read_csv(destination / 'route_edges.csv')
    needed = {row['arc_id'] for row in old}
    scenario = {row['arc_id']: row for row in iter_csv(destination/'scenario_edges.csv') if row['arc_id'] in needed}
    legal = all(scenario[row['arc_id']]['allowed'] == '1' for row in old)
    frozen_time = sum(float(scenario[row['arc_id']]['travel_time_s']) for row in old) if legal else None
    rows = []
    for label, edges, time in [('BASELINE_ORIGINAL_MODEL', old, sum(float(e['travel_time_s']) for e in old)),
                               ('BASELINE_UNDER_FROZEN_TRAFFIC', old, frozen_time),
                               ('TRAFFIC_ROUTE_UNDER_FROZEN_TRAFFIC', new, sum(float(e['travel_time_s']) for e in new))]:
        rows.append(dict(route=label, distance_m=sum(float(e['length_m']) for e in edges),
                         modeled_time_s=time if time is not None else '',
                         traversable=1 if time is not None else 0))
    if frozen_time is not None and rows[2]['modeled_time_s'] > frozen_time + .01:
        raise StopLive('Traffic route is slower than the baseline under the same frozen scenario.')
    write_csv(directory/'comparison.csv', ['route', 'distance_m', 'modeled_time_s', 'traversable'], rows)
    root = ET.parse(destination/'route.svg').getroot()
    base = ET.parse(baseline/'route.svg').getroot()
    if root.get('viewBox') != base.get('viewBox'):
        raise StopLive('Comparison map transforms differ.')
    route_layer = root.find(".//*[@id='route-layer']")
    line = copy.deepcopy(base.find(".//*[@id='route-path']"))
    line.attrib.update(id='comparison-baseline', stroke='#a2b0c4', fill='none',
                       **{'stroke-width': '1', 'stroke-dasharray': '5 3'})
    root.insert(list(root).index(route_layer), line)
    root.set('height', '1240'); root.set('viewBox', '0 0 1200 1240')
    ET.SubElement(root, tag('rect'), {'x': '0', 'y': '1100', 'width': '1200', 'height': '140', 'fill': '#101827'})
    texts = [f"Dashed gray: baseline | {rows[0]['distance_m']/1000:.3f} km | original model {rows[0]['modeled_time_s']/60:.2f} min",
             f"Colored: traffic-aware | {rows[2]['distance_m']/1000:.3f} km | frozen traffic/model {rows[2]['modeled_time_s']/60:.2f} min",
             ('Baseline evaluated with the SAME frozen traffic: ' +
              (f'{frozen_time/60:.2f} min' if legal else 'NOT TRAVERSABLE (closure/access)')),
             'Times are modeled estimates, not measured journey times. Partial approximate traffic coverage.']
    if replay: texts[3] = 'OFFLINE HISTORICAL REPLAY. ' + texts[3]
    if fixture: texts[3] = 'TEST FIXTURE - NOT LIVE. ' + texts[3]
    for i, text in enumerate(texts):
        ET.SubElement(root, tag('text'), {'x': '48', 'y': str(1125+27*i), 'fill': '#dbe4ef',
                                        'font-family': 'sans-serif', 'font-size': '13'}).text = text
    ET.ElementTree(root).write(directory/'comparison.svg', encoding='utf-8', xml_declaration=True)
    return dict(rows=rows, svg=str(directory/'comparison.svg'), csv=str(directory/'comparison.csv'))


def write_snapshot(directory, args, router, osm, restrictions, fixture):
    names = ['live-closures.csv', 'live-traffic.csv', 'live-observations.csv', 'sampled-targets.csv']
    spec = dict(version=1, start=args.start, goal=args.goal, seed=42, queries=10, repeats=5,
                fixture=fixture, router_sha256=sha256(router), map_sha256=sha256(osm),
                restrictions_sha256=sha256(restrictions) if restrictions else None,
                files={name: sha256(directory/name) for name in names},
                route_edges_sha256=sha256(directory/'route/route_edges.csv'))
    atomic_json(directory/'replay-spec.json', spec)


def routing_command(args, router, osm, restrictions=None):
    command = [str(router), '--osm', str(osm), '--nodes', 'all', '--profile', 'car', '--objective', 'time',
            '--from-latlon', args.start, '--to-latlon', args.goal, '--seed', '42', '--queries', '10', '--repeats', '5']
    if restrictions:
        command += ['--restrictions', str(restrictions)]
    return command


def compact_background(file):
    """Batch uniform background segments without changing road/route geometry."""
    if not file.exists():
        return False
    ET.register_namespace('', SVG_NS)
    tree = ET.parse(file)
    group = tree.getroot().find(".//*[@id='road-layer']")
    if group is None or len(group) < 1000:
        return False
    tag = '{' + SVG_NS + '}path'
    if any(child.tag != tag or set(child.attrib) != {'d'} or len(child) for child in group):
        return False  # Preserve nonuniform/user-customized background elements.
    geometry = ' '.join(child.get('d') for child in group)
    group[:] = [ET.Element(tag, {'id': 'road-geometry', 'd': geometry})]
    tree.write(file, encoding='utf-8', xml_declaration=True)
    return True


def traffic_directions_svg(destination):
    """Preserve final traffic styling in the C++ engine's separate directions map."""
    file = destination/'directions.svg'
    if not file.exists():
        return dict(available=False, reason='Rebuild the C++ engine with turn-by-turn directions support.')
    original = ET.parse(file).getroot()
    root = ET.parse(destination/'route.svg').getroot()
    for name in ['height', 'viewBox']:
        root.set(name, original.attrib[name])
    for identity in ['directions-background', 'maneuver-marker-layer', 'directions-layer']:
        group = original.find(".//*[@id='"+identity+"']")
        if group is None:
            raise StopLive('C++ directions SVG is missing its '+identity+' element.')
        root.append(copy.deepcopy(group))
    ET.ElementTree(root).write(file, encoding='utf-8', xml_declaration=True)
    return dict(available=True, svg=str(file), text=str(destination/'directions.txt'),
                csv=str(destination/'directions.csv'), warnings=str(destination/'directions_warnings.csv'),
                maneuvers=len(read_csv(destination/'directions.csv')), live_location=False)


def write_interactive_viewer(directory, manifest=None):
    """Write a self-contained, offline pan/zoom map using saved route files."""
    import re
    directory = Path(directory)
    source = directory/'route.svg'
    text = source.read_text(encoding='utf-8')
    if '<!DOCTYPE' in text.upper() or '<!ENTITY' in text.upper():
        raise StopLive('Interactive viewer does not accept SVG DTDs/entities.')
    original = ET.fromstring(text)
    tag = lambda name: '{' + SVG_NS + '}' + name
    root = ET.Element(tag('svg'), {'viewBox': '0 0 1200 1100', 'aria-label': 'Saved Jaipur road route'})
    allowed_tags = {'g', 'path', 'polyline', 'circle', 'title', 'desc'}
    allowed_attrs = {'id', 'd', 'points', 'cx', 'cy', 'r', 'fill', 'stroke', 'stroke-width', 'opacity',
                     'stroke-linecap', 'stroke-linejoin', 'stroke-dasharray', 'vector-effect', 'transform',
                     'pointer-events', 'data-source', 'data-way', 'data-segment', 'data-direction'}
    def clean(element):
        local = element.tag.rsplit('}', 1)[-1]
        if local not in allowed_tags:
            return None
        attrs = {key: value for key, value in element.attrib.items() if key in allowed_attrs and
                 'url(' not in value.lower() and 'javascript:' not in value.lower()}
        result = ET.Element(tag(local), attrs)
        if local in ('title', 'desc'):
            result.text = element.text
        for child in element:
            sanitized = clean(child)
            if sanitized is not None:
                result.append(sanitized)
        return result
    order = ['road-layer', 'tomtom-marker-layer', 'route-layer', 'endpoint-layer']
    colors = {}
    for identity in order:
        layer = original.find(".//*[@id='"+identity+"']")
        if layer is None:
            continue
        if identity == 'road-layer' and len(layer)>1000 and all(child.tag==tag('path') and set(child.attrib)=={'d'} and not len(child) for child in layer):
            sanitized = ET.Element(tag('g'), {key:value for key,value in layer.attrib.items() if key in allowed_attrs and 'url(' not in value.lower() and 'javascript:' not in value.lower()})
            ET.SubElement(sanitized, tag('path'), {'id':'road-geometry', 'd':' '.join(child.get('d') for child in layer)})
        else:
            sanitized = clean(layer)
        root.append(sanitized)
        for path in layer.iter(tag('path')):
            if path.get('data-source') and path.get('stroke'):
                colors[path.get('data-source')] = path.get('stroke')
    route = original.find(".//*[@id='route-path']")
    points = [list(map(float, pair.split(','))) for pair in route.get('points','').split()] if route is not None else []
    if any(len(p)!=2 or not all(math.isfinite(v) for v in p) for p in points):
        raise StopLive('Interactive viewer: invalid route coordinates.')
    steps = []
    directions = directory/'directions.csv'
    if directions.exists():
        for row in iter_csv(directions):
            index = int(row['route_index'])
            if not 0<=index<len(points):
                raise StopLive('Interactive viewer: direction point does not match route.')
            at = float(row['at_m'])
            if not math.isfinite(at) or at<0:
                raise StopLive('Interactive viewer: invalid direction distance.')
            steps.append(dict(step=int(row['step']), route_index=index, at_m=at, instruction=row['instruction']))
    fields = {}
    if (directory/'summary.txt').exists():
        fields = dict(line.split(': ',1) for line in (directory/'summary.txt').read_text(encoding='utf-8').splitlines() if ': ' in line)
    summary = [] if fields.get('Route found','1')!='0' else ['No route found']
    found = fields.get('Route found','1')!='0'
    if found and 'Route distance (m, between snapped nodes)' in fields:
        summary.append(f"{float(fields['Route distance (m, between snapped nodes)'])/1000:.2f} km")
    if found and 'Route modeled travel time (s)' in fields:
        summary.append(f"{float(fields['Route modeled travel time (s)'])/60:.2f} modeled min")
    if 'Nodes' in fields:
        summary.append(f"{int(fields['Nodes']):,} road nodes")
    if manifest is None and directory.name not in ('baseline','pass-1') and (directory.parent/'live-manifest.json').exists():
        manifest = json.loads((directory.parent/'live-manifest.json').read_text(encoding='utf-8'))
    manifest = manifest or {}
    mode = ('TEST FIXTURE - NOT LIVE' if 'TEST_FIXTURE' in manifest.get('data_mode','') else
            'Historical traffic snapshot' if 'REPLAY' in manifest.get('status','') else
            'Partial traffic snapshot' if manifest.get('provider') and manifest.get('status')=='PARTIAL_LIVE_COVERAGE' else
            'Incomplete saved run' if manifest.get('provider') else 'Offline estimated speeds')
    names = {'TOMTOM_FRESH':'TomTom fetched in saved run', 'TOMTOM_CACHED':'TomTom cached in saved run',
             'TOMTOM_CAPPED_TO_MODEL':'TomTom capped to model', 'BASELINE_ESTIMATE':'Estimated speeds'}
    legend = [dict(label=names.get(key,key), color=color) for key,color in colors.items()]
    if not legend:
        legend = [dict(label='Estimated route',color=route.get('stroke','#ffe34d') if route is not None else '#ffe34d')]
    coverage_rows = manifest.get('route_coverage',{}).get('distance_by_retrieval',[])
    if not coverage_rows and (directory/'coverage_summary.csv').exists():
        coverage_rows = list(iter_csv(directory/'coverage_summary.csv'))
    labels = {'FETCHED_NOW':'fetched in run', 'CACHED_RECENT':'cached in run', 'BASELINE_ESTIMATE':'estimated'}
    coverage = ' | '.join(f"{labels.get(row['source'],row['source'])}: {float(row['percent']):.1f}%" for row in coverage_rows)
    data = dict(points=points,steps=steps,legend=legend,summary=' | '.join(summary),mode=mode,coverage=coverage,
                traffic=bool(manifest.get('provider')),svg_file='directions.svg' if (directory/'directions.svg').is_file() else 'route.svg',has_directions=directions.is_file())
    payload = json.dumps(data,ensure_ascii=True,allow_nan=False).replace('<','\\u003c').replace('>','\\u003e').replace('&','\\u0026')
    ET.register_namespace('', SVG_NS)
    markup = ET.tostring(root,encoding='unicode')
    template = (Path(__file__).resolve().parent/'map_viewer.html').read_text(encoding='utf-8')
    values = {'@@SVG@@':markup,'@@DATA@@':payload}
    document = re.sub(r'@@SVG@@|@@DATA@@',lambda match:values[match.group()],template)
    output = directory/'directions.html'
    output.write_text(document,encoding='utf-8')
    return output


def finish_outputs(args, directory, baseline, destination, audits, manifest, fixture, replay=False, can_open=True):
    if 'Route found: 1' not in (destination/'summary.txt').read_text(encoding='utf-8'):
        raise StopLive('No traversable traffic-aware route. No viewer opened.')
    compact_background(baseline/'route.svg')
    compact_background(destination/'route.svg')
    compact_background(destination/'directions.svg')
    svg = destination / 'route.svg'
    text = svg.read_text(encoding='utf-8').replace('min (model)', 'min (partial live/model)')
    credit = '<text x="650" y="1060" font-family="sans-serif" font-size="13" fill="#a2b0c4">Traffic &#169; TomTom | partial approximate snapshot</text>'
    svg.write_text(text.replace('</svg>', credit + '</svg>'), encoding='utf-8')
    manifest['route_coverage'] = coverage_overlay(destination, baseline, audits, fixture=fixture,
                                                 replay=replay, markers=not args.no_markers)
    manifest['comparison'] = comparison(directory, baseline, destination, manifest['route_coverage'], replay, fixture)
    manifest['directions'] = traffic_directions_svg(destination)
    viewer = write_interactive_viewer(destination, manifest)
    manifest['viewer_html'] = str(viewer)
    with (destination / 'summary.txt').open('a', encoding='utf-8') as stream:
        stream.write('\n' + ('OFFLINE HISTORICAL SNAPSHOT: ' if replay else 'PARTIAL LIVE SNAPSHOT: ') +
                     'Approximate geometry match; unobserved arcs retain baseline estimates. '
                     'Provider measurement time unavailable; retrieval times in ../live-observations.csv. '
                     'C++ speed caps still apply. Traffic data: TomTom.\n')
    manifest['route_svg'] = str(svg)
    manifest['auto_opened'] = False
    path = directory / 'live-manifest.json'
    atomic_json(path, manifest)
    print(f"Applied {manifest['applied_segments']} sampled segments; all other arcs retain baseline estimates.")
    print(f"Network attempts: {manifest['requests_this_run']}; no polling or retries.")
    for row in manifest['route_coverage']['distance_by_retrieval']:
        label = row['source'] + (' (saved run)' if replay else '')
        print(f"Route distance {label}: {row['percent']:.2f}% ({row['length_m']:.1f} m)")
    print('Route SVG:', svg)
    print('Comparison SVG:', directory/'comparison.svg')
    if manifest['directions']['available']:
        print('Turn-by-turn:', destination/'directions.txt')
        print('Directions SVG:', destination/'directions.svg')
    print('Interactive directions:', viewer)
    print('Coverage/provenance:', path)
    if not args.no_open and can_open:
        try:
            manifest['auto_opened'] = open_route(viewer)        
        except OSError:
            pass
        if not manifest['auto_opened']:
            print('Could not open the viewer automatically. Open the printed SVG path manually.')
    atomic_json(path, manifest)
    return directory, manifest


def replay_run(args, router, osm, restrictions, child_env):
    # This path never reads a credential, touches live state/cache, or invokes transport.
    source = Path(args.replay).resolve()
    spec = json.loads((source/'replay-spec.json').read_text(encoding='utf-8'))
    if (spec.get('version') != 1 or spec.get('seed') != 42 or spec.get('queries') != 10 or
            spec.get('repeats') != 5 or type(spec.get('fixture')) is not bool):
        raise StopLive('Unsupported replay specification.')
    for path, field in [(router, 'router_sha256'), (osm, 'map_sha256'), (restrictions, 'restrictions_sha256')]:
        if (sha256(path) if path else None) != spec[field]:
            raise StopLive('Replay input changed: ' + (path.name if path else 'restriction source') + '. No requests made.')
    names = ['live-closures.csv', 'live-traffic.csv', 'live-observations.csv', 'sampled-targets.csv']
    for name in names:
        if sha256(source/name) != spec['files'][name]:
            raise StopLive('Frozen snapshot changed: ' + name + '. No requests made.')
    args.start, args.goal = spec['start'], spec['goal']
    directory = Path(args.out) / ('replay-' + utcnow().strftime('%Y%m%dT%H%M%S%fZ'))
    directory.mkdir(parents=True)
    for name in names:
        (directory/name).write_bytes((source/name).read_bytes())
    common = routing_command(args, router, osm, restrictions)
    baseline, destination = directory/'baseline', directory/'route'
    subprocess.run(common + ['--out', str(baseline)], check=True, env=child_env)
    subprocess.run(common + ['--closures', str(directory/'live-closures.csv'), '--traffic',
                            str(directory/'live-traffic.csv'), '--out', str(destination)], check=True, env=child_env)
    if sha256(destination/'route_edges.csv') != spec['route_edges_sha256']:
        raise StopLive('Replay route differs from saved route. No requests made.')
    audits = read_csv(directory/'live-observations.csv')
    manifest = dict(provider='TomTom Flow Segment Data v4', status='OFFLINE_HISTORICAL_REPLAY',
                    data_mode='TEST_FIXTURE_NOT_LIVE' if spec['fixture'] else 'OFFLINE_HISTORICAL_REPLAY',
                    requests_this_run=0, replay_source=str(source), route_reproduced=True,
                    applied_segments=len(read_csv(directory/'live-traffic.csv')) + len(read_csv(directory/'live-closures.csv')),
                    benchmark=dict(seed=42, queries=10, repeats=5, timings='Remeasured; timings may vary'), key_saved=False)
    (directory/'replay-spec.json').write_bytes((source/'replay-spec.json').read_bytes())
    return finish_outputs(args, directory, baseline, destination, audits, manifest, spec['fixture'],
                          replay=True, can_open=not spec['fixture'])


def map_inputs(osm):
    digest = sha256(osm)
    if digest not in MAP_SNAPSHOTS:
        raise StopLive('Map differs from the registered Jaipur snapshots; matching must be revalidated.')
    metadata = MAP_SNAPSHOTS[digest]
    restrictions = osm.parent/'jaipur-restrictions.osm' if metadata['restrictions_sha256'] else None
    if restrictions and (not restrictions.is_file() or sha256(restrictions) != metadata['restrictions_sha256']):
        raise StopLive('Central Jaipur restriction supplement is missing or changed.')
    if not restrictions and osm.name == 'jaipur.osm':
        raise StopLive('Keep the expanded snapshot named jaipur-expanded.osm to avoid the legacy supplement auto-loader.')
    return restrictions, dict(name=metadata['name'], map_sha256=digest,
                              restrictions='separate pinned supplement' if restrictions else 'embedded in road snapshot')


def run(args, transport=http_flow, key=None, state_directory=None):
    router = Path(args.router).resolve()
    map_name = 'data/jaipur-expanded.osm'
    if args.replay and not args.osm:
        saved = json.loads((Path(args.replay)/'replay-spec.json').read_text(encoding='utf-8'))
        metadata = MAP_SNAPSHOTS.get(saved.get('map_sha256'))
        if not metadata:
            raise StopLive('Replay references an unregistered map snapshot. No requests made.')
        map_name = str(Path('data')/metadata['filename'])
    osm = Path(args.osm or map_name).resolve()
    if not router.is_file() or not osm.is_file():
        raise StopLive('Router executable or map missing. Install the expanded map or pass --osm data/jaipur.osm.')
    restrictions, dataset = map_inputs(osm)
    child_env = {k: v for k, v in os.environ.items() if k.upper() != 'TOMTOM_API_KEY'}
    if args.replay:
        return replay_run(args, router, osm, restrictions, child_env)
    state = Path(state_directory) if state_directory else Path(__file__).resolve().parent.parent / '.live-state'
    cache = state / 'cache'; cache.mkdir(parents=True, exist_ok=True)
    with exclusive_lock(state / 'usage.lock'):
        ledger_path = state / 'usage.json'
        ledger = json.loads(ledger_path.read_text()) if ledger_path.exists() else new_ledger(utcnow())
        normalize_ledger(ledger, utcnow()); atomic_json(ledger_path, ledger)
        directory = Path(args.out) / ('run-' + utcnow().strftime('%Y%m%dT%H%M%S%fZ'))
        directory.mkdir(parents=True)
        common = routing_command(args, router, osm, restrictions)
        baseline, destination = directory/'baseline', directory/'route'
        subprocess.run(common + ['--out', str(baseline)], check=True, env=child_env)
        first_limit = (args.max_requests + 1)//2 if args.second_pass else args.max_requests
        compact_background(baseline/'route.svg')
        targets, total = select_targets(baseline, first_limit)
        if key is None:
            key = os.environ.get('TOMTOM_API_KEY')
            if not key:
                if not sys.stdin.isatty():
                    raise StopLive('Use an interactive CMD/terminal for hidden key entry, or set TOMTOM_API_KEY locally.')
                key = getpass.getpass('TomTom FREE-account API key (hidden; never saved): ')
        if not key or not key.strip():
            raise StopLive('No key supplied; no network request made.')
        audits, closures, traffic, attempted, passes = [], [], [], [], []
        budget = dict(limit=args.max_requests, used=0)
        manifest = dict(provider='TomTom Flow Segment Data v4', status='PARTIAL_LIVE_COVERAGE',
                        data_mode='LIVE_NETWORK_OR_RECENT_CACHE' if transport is http_flow else 'TEST_FIXTURE_NOT_LIVE',
                        provider_measurement_timestamp='NOT_SUPPLIED', key_saved=False, route_svg=None,
                        local_daily_limit=DAILY_LIMIT, local_monthly_limit=MONTHLY_LIMIT,
                        max_per_run=args.max_requests, cache_ttl_seconds=CACHE_SECONDS,
                        second_pass_enabled=args.second_pass, dataset=dataset,
                        benchmark=dict(seed=42, queries=10, repeats=5),
                        matching='APPROXIMATE one-way geometry; not verified lane/directional map conflation',
                        unsupported=['lane-level live traffic', 'scheduled conditions', 'full-network live coverage', 'provider measurement-time freshness'])
        closure_path, traffic_path = directory/'live-closures.csv', directory/'live-traffic.csv'
        def save_inputs():
            write_csv(closure_path, ['way_id', 'segment', 'direction', 'reason'], closures)
            write_csv(traffic_path, ['way_id', 'segment', 'direction', 'speed_kph', 'reason'], traffic)
            if attempted:
                write_csv(directory/'sampled-targets.csv', list(attempted[0]), attempted)
            if audits:
                write_csv(directory/'live-observations.csv', list(audits[0]), audits)
        failure = None
        try:
            for pass_index in range(2 if args.second_pass else 1):
                start_used, start_audits = budget['used'], len(audits)
                for target in targets:
                    attempted.append(target)
                    sample = observation(target, key, cache, ledger, ledger_path, transport, budget=budget)
                    flow = sample['flow']; match = spatial_match(target, flow)
                    audits.append(dict(way_id=target['way_id'], segment=target['segment'], direction=target['direction'],
                                       retrieval=sample['source'], fetched_utc=sample['fetched_utc'],
                                       provider_observation_utc='NOT_SUPPLIED', **match, confidence=flow['confidence'],
                                       reported_speed_kph=flow['currentSpeed'], reported_road_closure=flow['roadClosure']))
                    if match['accepted']:
                        row = dict(way_id=target['way_id'], segment=target['segment'], direction=target['direction'],
                                   reason='TomTom retrieved ' + sample['fetched_utc'] + '; approximate geometry match; observation time unavailable')
                        if flow['roadClosure']:
                            closures.append(row)
                        else:
                            traffic.append(dict(row, speed_kph=f"{flow['currentSpeed']:.3f}"))
                passes.append(dict(pass_number=pass_index+1, samples=len(audits)-start_audits,
                                   network_attempts=budget['used']-start_used))
                save_inputs()
                if not closures and not traffic:
                    break
                output = directory/'pass-1' if args.second_pass and pass_index == 0 else destination
                subprocess.run(common + ['--closures', str(closure_path), '--traffic', str(traffic_path),
                                         '--out', str(output)], check=True, env=child_env)
                if pass_index == 0 and args.second_pass:
                    remaining = args.max_requests - len(attempted)
                    excluded = {(t['way_id'], t['segment'], t['direction']) for t in attempted}
                    compact_background(output/'route.svg')
                    targets, _ = select_targets(output, remaining, exclude=excluded, allow_empty=True)
                    if not targets:
                        # No further suitable samples: use the first pass's frozen inputs.
                        subprocess.run(common + ['--closures', str(closure_path), '--traffic', str(traffic_path),
                                                 '--out', str(destination)], check=True, env=child_env)
                        break
        except (StopLive, subprocess.CalledProcessError) as error:
            failure = str(error) if isinstance(error, StopLive) else 'C++ router failed.'
        key = None
        save_inputs()
        manifest.update(requests_this_run=budget['used'], target_segments=len(attempted), passes=passes,
                        applied_segments=len(closures)+len(traffic), retained_directed_arcs=total,
                        unobserved_or_unapplied_arcs=total-len(closures)-len(traffic), failure=failure)
        path = directory/'live-manifest.json'
        if failure or not manifest['applied_segments']:
            manifest['status'] = 'STOPPED_NO_ROUTE' if failure else 'NO_APPLICABLE_LIVE_DATA'
            atomic_json(path, manifest)
            raise StopLive((failure or 'No acceptable recent matches; no live-labelled route generated.') + ' Audit: ' + str(path))
        try:
            write_snapshot(directory, args, router, osm, restrictions, transport is not http_flow)
            return finish_outputs(args, directory, baseline, destination, audits, manifest,
                                  fixture=transport is not http_flow, can_open=transport is http_flow)
        except (OSError, ValueError, KeyError, StopLive, ET.ParseError):
            manifest['status'] = 'OUTPUT_VALIDATION_FAILED'; atomic_json(path, manifest)
            raise StopLive('Output validation failed; no viewer opened. Inspect run diagnostics.') from None


def parser():
    result = argparse.ArgumentParser(description=__doc__)
    result.add_argument('--version', action='version', version='city-router live bridge 2.3')
    result.add_argument('--router', default='build-local/city-router.exe')
    result.add_argument('--osm', help='Defaults to data/jaipur-expanded.osm; replay selects its registered snapshot automatically')
    result.add_argument('--out', default='live-results')
    result.add_argument('--max-requests', type=int, choices=range(1, 11), default=5)
    result.add_argument('--second-pass', action='store_true', help='Split the SAME request/sample budget across two sampling passes')
    result.add_argument('--replay', metavar='RUN_DIRECTORY', help='Replay a saved snapshot offline; zero API calls')
    result.add_argument('--no-markers', action='store_true', help='Color route segments without small TomTom dots')
    result.add_argument('--no-open', action='store_true', help='Save the final map without opening its default viewer')
    result.add_argument('--from', dest='start', default='26.8900,75.7800')
    result.add_argument('--to', dest='goal', default='26.9450,75.8400')
    return result


if __name__ == '__main__':
    try:
        run(parser().parse_args())
    except (StopLive, OSError, ValueError, KeyError, subprocess.CalledProcessError, EOFError) as error:
        # HTTP transport errors are sanitized before arriving here; key is never an argument.
        print('Stopped:', str(error), file=sys.stderr)
        sys.exit(1)
