"""Offline audit of the pinned larger extract and an optional generated route."""
import argparse
import csv
import hashlib
import json
from pathlib import Path
import xml.etree.ElementTree as ET


def rows(file):
    with file.open(encoding='utf-8', newline='') as stream:
        yield from csv.DictReader(stream)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--osm', default='data/jaipur-expanded.osm')
    parser.add_argument('--results', help='Optional full-graph route output directory to audit')
    args = parser.parse_args()
    osm = Path(args.osm)
    manifest = json.loads(osm.with_suffix('.manifest.json').read_text(encoding='utf-8'))
    assert hashlib.sha256(osm.read_bytes()).hexdigest() == manifest['sha256'], 'Changed map bytes'
    nodes, ways, missing_nodes, relation_ways, relation_nodes = set(), set(), set(), set(), set()
    counts = dict(node=0, way=0, relation=0)
    for event, element in ET.iterparse(osm, events=('end',)):
        if element.tag == 'remark':
            raise AssertionError('Overpass error remark in extract')
        if element.tag not in counts:
            continue
        counts[element.tag] += 1
        if element.tag == 'node':
            identifier = element.attrib['id']
            assert identifier not in nodes, 'Duplicate node'
            nodes.add(identifier)
        elif element.tag == 'way':
            identifier = element.attrib['id']
            assert identifier not in ways, 'Duplicate way'
            ways.add(identifier)
            missing_nodes.update(child.attrib['ref'] for child in element.findall('nd') if child.attrib['ref'] not in nodes)
        else:
            for child in element.findall('member'):
                if child.get('type') == 'way':
                    relation_ways.add(child.attrib['ref'])
                elif child.get('type') == 'node':
                    relation_nodes.add(child.attrib['ref'])
        element.clear()
    assert counts == manifest['source_objects'], 'Object inventory differs'
    assert not missing_nodes-nodes, 'Way references a missing node'
    assert not relation_ways-ways and not relation_nodes-nodes, 'Incomplete restriction member geometry'
    assert counts['node'] > 35112 and counts['way'] > 7993, 'Extract did not expand'
    if args.results:
        directory = Path(args.results)
        fields = dict(line.split(': ', 1) for line in (directory/'summary.txt').read_text().splitlines() if ': ' in line)
        assert fields['Requested node cap'] == 'all', 'Full-map mode required'
        assert int(fields['Nodes']) == 371864, 'Expected full pinned road graph'
        assert int(fields['Applied restrictions']) == 77, 'Unexpected car restriction inventory'
        assert fields['Route found'] == '1', 'Test route unreachable'
        directions = list(rows(directory/'directions.csv'))
        assert directions[0]['kind'].startswith('START') and directions[-1]['kind'] == 'ARRIVE'
        meters = sum(float(row['distance_m']) for row in directions)
        seconds = sum(float(row['modeled_time_s']) for row in directions)
        assert abs(meters-float(fields['Route distance (m, between snapped nodes)'])) < 1e-5
        assert abs(seconds-float(fields['Route modeled travel time (s)'])) < 1e-5
        assert len(directions) < int(fields['Route nodes']), 'Instructions were not grouped'
        for row in rows(directory/'benchmark.csv'):
            if row['found'] == '1':
                assert abs(float(row['travel_time_s'])-float(row['astar_travel_time_s'])) <= 1e-7*max(1.,float(row['travel_time_s']))
        root = ET.parse(directory/'directions.svg').getroot()
        assert root.find(".//*[@id='directions-layer']") is not None
        assert root.find(".//*[@id='maneuver-marker-layer']") is not None
        print('PASS: full 371,864-node graph, car restrictions, grouped directions, matching lengths/times, paired search results and SVG.')
    print('PASS: pinned expanded map checksum, object inventory and complete way/restriction references.')


if __name__ == '__main__':
    main()
