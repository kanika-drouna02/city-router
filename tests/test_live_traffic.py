"""Offline tests. No real key, HTTP request or provider quota is used."""
import datetime as dt
import importlib.util
import json
from pathlib import Path
import tempfile
import unittest
from unittest import mock
import contextlib
import io

module = Path(__file__).resolve().parents[1] / 'tools/live_traffic.py'
spec = importlib.util.spec_from_file_location('live', module)
live = importlib.util.module_from_spec(spec); spec.loader.exec_module(live)
BODY = b'<flowSegmentData><currentSpeed>12</currentSpeed><freeFlowSpeed>40</freeFlowSpeed><confidence>0.95</confidence><roadClosure>false</roadClosure><coordinates><coordinate><latitude>26.919</latitude><longitude>75.818</longitude></coordinate><coordinate><latitude>26.919</latitude><longitude>75.820</longitude></coordinate></coordinates></flowSegmentData>'
TARGET = dict(latitude=26.919, longitude=75.819, from_lat=26.919, from_lon=75.818, to_lat=26.919, to_lon=75.820)
NOW = dt.datetime(2026, 12, 28, 10, tzinfo=dt.timezone.utc)


class ConnectorTests(unittest.TestCase):
    def coverage_fixture(self, folder, retrieval='FETCHED_NOW', effective='8'):
        folder=Path(folder); base=folder/'baseline'; route=folder/'route';base.mkdir();route.mkdir()
        def rows(path, fields, values): live.write_csv(path,fields,values)
        node_fields=['osm_node_id']
        rows(base/'route.csv',node_fields,[{'osm_node_id':str(n)} for n in (1,2,3,4)])
        rows(route/'route.csv',node_fields,[{'osm_node_id':str(n)} for n in (1,2,4)])
        edge_fields=['way_id','segment','forward','from_osm_node','to_osm_node','length_m','effective_speed_kph','base_speed_kph']
        def edge(way,a,b,length,speed='25'):
            return dict(way_id=str(way),segment='0',forward='1',from_osm_node=str(a),to_osm_node=str(b),length_m=str(length),effective_speed_kph=speed,base_speed_kph='25')
        rows(base/'route_edges.csv',edge_fields,[edge(10,1,2,100),edge(30,2,3,100),edge(40,3,4,100)])
        rows(route/'route_edges.csv',edge_fields,[edge(10,1,2,100,effective),edge(20,2,4,200)])
        rows(folder/'sampled-targets.csv',['way_id','segment','direction'],[dict(way_id='10',segment='0',direction='forward'),dict(way_id='30',segment='0',direction='forward')])
        template='''<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 1200 1100"><desc id="map-description"/><g id="road-layer"/><g id="route-layer"><polyline id="route-path" stroke="#ffe34d" stroke-width="1" points="POINTS"/></g><g id="endpoint-layer"/><g><text y="1014">Fastest route</text></g></svg>'''
        (base/'route.svg').write_text(template.replace('POINTS','100,200 200,200 300,200 400,200'))
        (route/'route.svg').write_text(template.replace('POINTS','100,200 200,200 400,200'))
        audit=dict(way_id='10',segment='0',direction='forward',accepted=True,status='APPROXIMATE_GEOMETRY_MATCH',reported_speed_kph=8,reported_road_closure=False,fetched_utc=NOW.isoformat(),retrieval=retrieval)
        closure=dict(audit,way_id='30',reported_road_closure=True,reported_speed_kph=0)
        return base,route,[audit,closure]

    def test_route_coverage_fresh_cached_capped_and_estimated(self):
        for retrieval,effective,category in [('FETCHED_NOW','8','TOMTOM_FRESH'),('CACHED_RECENT','8','TOMTOM_CACHED'),('FETCHED_NOW','5','TOMTOM_CAPPED_TO_MODEL')]:
            with tempfile.TemporaryDirectory() as folder:
                base,route,audits=self.coverage_fixture(folder,retrieval,effective)
                info=live.coverage_overlay(route,base,audits,fixture=True)
                self.assertEqual(info['route_segments'],{category:1,'BASELINE_ESTIMATE':1})
                self.assertEqual(info['route_tomtom_informed_length_m'],100)
                self.assertEqual(info['route_total_length_m'],300)
                text=(route/'route.svg').read_text()
                self.assertIn(live.COVERAGE_COLORS[category],text)
                self.assertNotIn('TOMTOM_CLOSURE',text)
                self.assertNotIn('sampled-coverage-layer',text)
                self.assertEqual(text.count('<circle'), 1)
                self.assertIn('TEST FIXTURE - NOT LIVE',text)
                root=live.ET.parse(route/'route.svg').getroot()
                self.assertEqual(len(root.findall(".//*[@id='route-coverage-layer']/{"+live.SVG_NS+"}path")),2)
                marker = root.find(".//*[@id='tomtom-marker-layer']")
                route_layer = root.find(".//*[@id='route-layer']")
                self.assertLess(list(root).index(marker), list(root).index(route_layer))
                self.assertTrue(0 <= float(marker.get('opacity')) <= 1)
                self.assertEqual(live.read_csv(route/'route_coverage.csv')[1]['source'],'BASELINE_ESTIMATE')

    def test_marker_switch_and_historical_coverage(self):
        with tempfile.TemporaryDirectory() as folder:
            base,route,audits=self.coverage_fixture(folder)
            info=live.coverage_overlay(route,base,audits,replay=True,markers=False)
            text=(route/'route.svg').read_text()
            self.assertNotIn('<circle',text)
            self.assertIn('OFFLINE HISTORICAL SNAPSHOT',text)
            self.assertIn('fetched in saved run',text)
            summary={row['source']:row for row in live.read_csv(route/'coverage_summary.csv')}
            self.assertAlmostEqual(float(summary['FETCHED_NOW']['percent']),100/3)
            self.assertAlmostEqual(float(summary['BASELINE_ESTIMATE']['percent']),200/3)

    def test_shared_run_budget_blocks_before_transport(self):
        with tempfile.TemporaryDirectory() as folder:
            cache=Path(folder);ledger=live.new_ledger(NOW);calls=[]
            def send(target,key): calls.append(1);return 200,BODY
            budget=dict(limit=1,used=0)
            live.observation(TARGET,'test',cache,ledger,cache/'usage.json',send,NOW,budget)
            # A cache hit spends no additional request.
            live.observation(TARGET,'test',cache,ledger,cache/'usage.json',send,NOW,budget)
            changed=dict(TARGET,longitude=75.821)
            with self.assertRaises(live.StopLive):
                live.observation(changed,'test',cache,ledger,cache/'usage.json',send,NOW,budget)
            self.assertEqual((len(calls),budget['used'],ledger['month_count']),(1,1,1))

    def test_directions_map_preserves_traffic_layers(self):
        with tempfile.TemporaryDirectory() as folder:
            base,route,audits=self.coverage_fixture(folder)
            # Model the additive layers produced by the C++ directions renderer.
            source=(route/'route.svg').read_text().replace('height="1100"','height="1400"')
            source=source.replace('viewBox="0 0 1200 1100"','viewBox="0 0 1200 1400"')
            source=source.replace('</svg>', '<rect id="directions-background"/><g id="maneuver-marker-layer"/><g id="directions-layer"/></svg>')
            (route/'directions.svg').write_text(source)
            live.write_csv(route/'directions.csv',['step','kind'],[dict(step=1,kind='START'),dict(step=2,kind='ARRIVE')])
            live.coverage_overlay(route,base,audits)
            # Test canvas dimensions are normally present on the real C++ SVG.
            root=live.ET.parse(route/'directions.svg').getroot();root.set('height','1400')
            live.ET.ElementTree(root).write(route/'directions.svg')
            info=live.traffic_directions_svg(route)
            result=live.ET.parse(route/'directions.svg').getroot()
            self.assertTrue(info['available']);self.assertEqual(info['maneuvers'],2)
            self.assertEqual(result.get('viewBox'),'0 0 1200 1400')
            for identity in ['route-coverage-layer','tomtom-marker-layer','maneuver-marker-layer','directions-layer']:
                self.assertIsNotNone(result.find(".//*[@id='"+identity+"']"))
            self.assertIn(live.COVERAGE_COLORS['TOMTOM_FRESH'],(route/'directions.svg').read_text())
        with tempfile.TemporaryDirectory() as folder:
            self.assertFalse(live.traffic_directions_svg(Path(folder))['available'])

    def test_map_registry_and_restriction_sources(self):
        with tempfile.TemporaryDirectory() as folder:
            root=Path(folder);osm=root/'jaipur-expanded.osm';osm.write_text('fixture')
            with mock.patch.object(live,'sha256',return_value=live.EXPANDED_MAP):
                rules,metadata=live.map_inputs(osm)
                self.assertIsNone(rules);self.assertEqual(metadata['map_sha256'],live.EXPANDED_MAP)
            with mock.patch.object(live,'sha256',return_value='unknown'):
                with self.assertRaises(live.StopLive):live.map_inputs(osm)
            central=root/'jaipur.osm';central.write_text('fixture')
            supplement=root/'jaipur-restrictions.osm';supplement.write_text('fixture')
            def hashed(path):
                return live.PINNED_MAP if path==central else live.MAP_SNAPSHOTS[live.PINNED_MAP]['restrictions_sha256']
            with mock.patch.object(live,'sha256',side_effect=hashed):
                rules,metadata=live.map_inputs(central)
                self.assertEqual(rules,supplement)
            with mock.patch.object(live,'sha256',return_value=live.EXPANDED_MAP):
                with self.assertRaises(live.StopLive):live.map_inputs(central)
        self.assertIsNone(live.parser().parse_args([]).osm)
        self.assertEqual((live.DAILY_LIMIT,live.MONTHLY_LIMIT),(50,1000))

    def test_background_batching_preserves_geometry_and_style(self):
        with tempfile.TemporaryDirectory() as folder:
            path=Path(folder)/'route.svg'
            ds=[f'M {i} 0 L {i} 1' for i in range(1001)]
            paths=''.join('<path d="'+d+'"/>' for d in ds)
            path.write_text('<svg xmlns="'+live.SVG_NS+'"><g id="road-layer" opacity="0.72" stroke="#43546d">'+paths+'</g><path id="route-path" stroke="#ffe34d" d="M 0 0 L 1 1"/></svg>')
            self.assertTrue(live.compact_background(path))
            root=live.ET.parse(path).getroot();roads=root.find(".//*[@id='road-layer']")
            self.assertEqual(len(roads),1);self.assertEqual(roads[0].get('d'),' '.join(ds))
            self.assertEqual(roads.get('opacity'),'0.72')
            self.assertEqual(root.find(".//*[@id='route-path']").get('stroke'),'#ffe34d')
            self.assertFalse(live.compact_background(path))
            path.write_text('<svg xmlns="'+live.SVG_NS+'"><g id="road-layer">'+paths.replace('<path ', '<path stroke="red" ',1)+'</g></svg>')
            self.assertFalse(live.compact_background(path))

    def test_closed_route_or_misplaced_overlay_is_rejected(self):
        with tempfile.TemporaryDirectory() as folder:
            base,route,audits=self.coverage_fixture(folder)
            audits[0]['reported_road_closure']=True
            with self.assertRaises(live.StopLive): live.coverage_overlay(route,base,audits)
        with tempfile.TemporaryDirectory() as folder:
            base,route,audits=self.coverage_fixture(folder)
            path=route/'route.svg';path.write_text(path.read_text().replace('200,200','250,200'))
            with self.assertRaises(live.StopLive): live.coverage_overlay(route,base,audits)

    def test_open_route_uses_local_default_viewer_without_requests(self):
        with tempfile.TemporaryDirectory() as folder:
            svg=Path(folder)/'route.svg';svg.write_text('<svg/>')
            if live.os.name=='nt':
                with mock.patch.object(live.os,'startfile') as opener:
                    self.assertTrue(live.open_route(svg));opener.assert_called_once_with(str(svg.resolve()))
            else:
                with mock.patch.object(live.webbrowser,'open',return_value=True) as opener:
                    self.assertTrue(live.open_route(svg));opener.assert_called_once()
        self.assertFalse(live.parser().parse_args([]).no_open)
        self.assertTrue(live.parser().parse_args(['--no-open']).no_open)

    def test_xml_rejects_missing_dtd_and_nonfinite(self):
        self.assertEqual(live.parse_flow(BODY)['currentSpeed'], 12)
        for body in (b'<flowSegmentData/>', b'<!DOCTYPE x><flowSegmentData/>',
                     BODY.replace(b'0.95', b'NaN'), BODY.replace(b'26.919', b'91.0'),
                     BODY.replace(b'<roadClosure>false', b'<roadClosure>unknown')):
            with self.assertRaises(live.StopLive): live.parse_flow(body)

    def test_geometry_and_confidence_filters(self):
        self.assertTrue(live.spatial_match(TARGET, live.parse_flow(BODY))['accepted'])
        for changed in (BODY.replace(b'75.818', b'75.822'), BODY.replace(b'26.919', b'26.929'),
                        BODY.replace(b'0.95', b'0.5'), BODY.replace(b'<currentSpeed>12', b'<currentSpeed>0')):
            self.assertFalse(live.spatial_match(TARGET, live.parse_flow(changed))['accepted'])
        closed = BODY.replace(b'<currentSpeed>12', b'<currentSpeed>0').replace(b'<roadClosure>false', b'<roadClosure>true')
        self.assertTrue(live.spatial_match(TARGET, live.parse_flow(closed))['accepted'])

    def test_cache_expiry_and_secret_exclusion(self):
        with tempfile.TemporaryDirectory() as folder:
            cache = Path(folder); ledger = live.new_ledger(NOW); path = cache/'usage.json'; calls=[]
            def send(target,key): calls.append(1); return 200, BODY
            first = live.observation(TARGET,'TEST-KEY-NEVER-REAL',cache,ledger,path,send,NOW)
            second = live.observation(TARGET,'TEST-KEY-NEVER-REAL',cache,ledger,path,send,NOW+dt.timedelta(seconds=5))
            self.assertEqual((first['source'], second['source'], len(calls)), ('FETCHED_NOW','CACHED_RECENT',1))
            raw = ''.join(p.read_text() for p in cache.glob('*.json'))
            self.assertNotIn('TEST-KEY-NEVER-REAL', raw); self.assertNotIn('api.tomtom.com', raw)
            self.assertIn('TEST_FIXTURE_NOT_LIVE', raw)
            live.observation(TARGET,'test',cache,ledger,path,send,NOW+dt.timedelta(seconds=301))
            self.assertEqual((len(calls),ledger['month_count']),(2,2))

    def test_budgets_before_transport_and_rollover(self):
        with tempfile.TemporaryDirectory() as folder:
            cache=Path(folder);path=cache/'usage.json';ledger=live.new_ledger(NOW);calls=[]
            def send(target,key): calls.append(1);return 200,BODY
            for day,month in ((50,0),(0,1000)):
                ledger.update(day_count=day,month_count=month)
                with self.assertRaises(live.StopLive): live.observation(TARGET,'test',cache,ledger,path,send,NOW)
            self.assertEqual(calls,[])
            live.normalize_ledger(ledger,dt.datetime(2027,1,1,tzinfo=dt.timezone.utc))
            self.assertEqual((ledger['day_count'],ledger['month_count']),(0,0))
            with self.assertRaises(live.StopLive): live.normalize_ledger(ledger,NOW)

    def test_429_and_network_errors_never_retry(self):
        with tempfile.TemporaryDirectory() as folder:
            cache=Path(folder);path=cache/'usage.json';ledger=live.new_ledger(NOW);calls=[]
            def quota(target,key): calls.append(1);return 429,b'MUST_NOT_SAVE'
            for _ in range(2):
                with self.assertRaises(live.StopLive): live.observation(TARGET,'test',cache,ledger,path,quota,NOW)
            self.assertEqual((len(calls),ledger['month_count']),(1,1));self.assertTrue(ledger['quota_blocked'])
            ledger['quota_blocked']=False
            def fail(target,key): calls.append(1);return 0,b''
            with self.assertRaises(live.StopLive): live.observation(TARGET,'test',cache,ledger,path,fail,NOW)
            self.assertEqual((len(calls),ledger['month_count']),(2,2))
            self.assertNotIn('MUST_NOT_SAVE',path.read_text())

    def test_cli_request_cap(self):
        self.assertEqual(live.parser().parse_args([]).max_requests,5)
        with contextlib.redirect_stderr(io.StringIO()), self.assertRaises(SystemExit):
            live.parser().parse_args(['--max-requests','11'])

    def test_fixed_host_and_no_redirect_following(self):
        connection=mock.Mock()
        connection.getresponse.return_value.status=302
        with mock.patch.object(live.http.client,'HTTPSConnection',return_value=connection) as constructor:
            status,body=live.http_flow(TARGET,'DUMMY-NOT-REAL')
        self.assertEqual((status,body),(302,b''))
        self.assertEqual(constructor.call_args.args[0],'api.tomtom.com')
        self.assertEqual(connection.request.call_count,1)
        connection.getresponse.return_value.read.assert_not_called()
        self.assertTrue(constructor.call_args.kwargs['context'].check_hostname)

    def test_csv_header_survives_empty_result(self):
        with tempfile.TemporaryDirectory() as folder:
            path=Path(folder)/'empty.csv';live.write_csv(path,['way_id','segment','direction','reason'],[])
            self.assertEqual(live.read_csv(path),[])
            self.assertIn('way_id',path.read_text())


if __name__ == '__main__': unittest.main()
