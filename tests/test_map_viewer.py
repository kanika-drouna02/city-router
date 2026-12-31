"""Offline viewer checks; no browser launch, credentials, map fetch or API calls."""
import importlib.util
import json
from pathlib import Path
import re
import tempfile
import unittest

script=Path(__file__).resolve().parents[1]/'tools/live_traffic.py'
spec=importlib.util.spec_from_file_location('live',script)
live=importlib.util.module_from_spec(spec);spec.loader.exec_module(live)


class ViewerTests(unittest.TestCase):
    def fixture(self,root):
        root=Path(root)
        (root/'route.svg').write_text('''<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 1200 1100">
        <script>alert('forbidden')</script><g id="road-layer" stroke="#43546d" opacity=".72"><path d="M 0 0 L 100 100"/></g>
        <g id="tomtom-marker-layer" opacity=".5"><circle cx="50" cy="50" r="5" fill="#c084fc"/></g>
        <g id="route-layer"><polyline id="route-path" points="0,0 100,100" stroke="#ffe34d"/>
        <path d="M 0 0 L 100 100" data-source="TOMTOM_CACHED" stroke="#c084fc" onclick="alert(1)"/></g>
        <g id="endpoint-layer"><circle cx="0" cy="0" r="3" fill="green"/></g></svg>''')
        evil='Turn onto </script><img src="https://example.invalid" onerror="alert(1)"> & Road'
        live.write_csv(root/'directions.csv',['step','route_index','at_m','instruction'],[
            dict(step=1,route_index=0,at_m=0,instruction=evil),dict(step=2,route_index=1,at_m=140,instruction='Arrive.')])
        (root/'summary.txt').write_text('Nodes: 371864\nRoute distance (m, between snapped nodes): 140\nRoute modeled travel time (s): 20\n')
        return root,evil

    def data(self,text):
        content=re.search(r'<script type="application/json" id="route-data">(.*?)</script>',text,re.S).group(1)
        return json.loads(content)

    def test_saved_geometry_style_instructions_and_no_external_assets(self):
        with tempfile.TemporaryDirectory() as folder:
            root,evil=self.fixture(folder);original=(root/'route.svg').read_bytes()
            output=live.write_interactive_viewer(root)
            text=output.read_text();data=self.data(text)
            self.assertEqual(data['points'],[[0.,0.],[100.,100.]])
            self.assertEqual(data['steps'][0]['instruction'],evil)
            self.assertEqual(data['legend'][0]['color'],'#c084fc')
            self.assertEqual((root/'route.svg').read_bytes(),original)
            self.assertIn('371,864 road nodes',data['summary'])
            self.assertIn("default-src 'none'",text)
            self.assertNotIn('onclick="alert',text)
            self.assertNotIn("alert('forbidden')",text)
            self.assertNotIn('<img src="https://example.invalid"',text)
            self.assertNotIn('<script src=',text)
            self.assertNotIn('fetch(',text)
            self.assertNotIn('XMLHttpRequest',text)
            self.assertIn('pointermove',text)
            self.assertIn('ResizeObserver',text)

    def test_provenance_and_replay_modes(self):
        for metadata,expected in [({},'Offline estimated speeds'),
                ({'provider':'TomTom','status':'PARTIAL_LIVE_COVERAGE'},'Partial traffic snapshot'),
                ({'provider':'TomTom','status':'OFFLINE_HISTORICAL_REPLAY'},'Historical traffic snapshot'),
                ({'data_mode':'TEST_FIXTURE_NOT_LIVE'},'TEST FIXTURE - NOT LIVE')]:
            with tempfile.TemporaryDirectory() as folder:
                root,_=self.fixture(folder)
                data=self.data(live.write_interactive_viewer(root,metadata).read_text())
                self.assertEqual(data['mode'],expected)

    def test_coverage_and_unreachable_outputs(self):
        with tempfile.TemporaryDirectory() as folder:
            root,_=self.fixture(folder)
            live.write_csv(root/'coverage_summary.csv',['source','length_m','percent'],[
                dict(source='CACHED_RECENT',length_m=14,percent=10),dict(source='BASELINE_ESTIMATE',length_m=126,percent=90)])
            data=self.data(live.write_interactive_viewer(root).read_text(encoding='utf-8'))
            self.assertIn('cached in run: 10.0%',data['coverage'])
            tree=live.ET.parse(root/'route.svg');tree.getroot().find(".//*[@id='route-layer']").clear();tree.write(root/'route.svg')
            live.write_csv(root/'directions.csv',['step','route_index','at_m','instruction'],[])
            (root/'summary.txt').write_text('Route found: 0\nNodes: 371864\nRoute modeled travel time (s): inf\n')
            data=self.data(live.write_interactive_viewer(root).read_text(encoding='utf-8'))
            self.assertEqual(data['steps'],[]);self.assertEqual(data['points'],[])
            self.assertIn('No route found',data['summary']);self.assertNotIn('inf',data['summary'])

    def test_invalid_indices_and_dtd_are_rejected(self):
        with tempfile.TemporaryDirectory() as folder:
            root,_=self.fixture(folder)
            content=(root/'directions.csv').read_text().replace('2,1,140','2,999,140')
            (root/'directions.csv').write_text(content)
            with self.assertRaises(live.StopLive):live.write_interactive_viewer(root)
        with tempfile.TemporaryDirectory() as folder:
            root,_=self.fixture(folder)
            (root/'route.svg').write_text('<!DOCTYPE svg><svg/>')
            with self.assertRaises(live.StopLive):live.write_interactive_viewer(root)


if __name__=='__main__':unittest.main()
