"""Offline tests. Add --browser to exercise the controls in local Chromium."""
import json
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile
import unittest

import atlas
import pairs


BROWSER = '--browser' in sys.argv
if BROWSER:
    sys.argv.remove('--browser')
OUT = pairs.BUILD / 'env1a'


def payload(html):
    return json.loads(html.split('<script id="data" type="application/json">')[1]
                      .split('</script>')[0])


class Atlas(unittest.TestCase):
    def test_example_round_trip(self):
        data = pairs.example()
        page = atlas.render(data)
        self.assertEqual(data, pairs.example())
        self.assertEqual(page, atlas.render(pairs.example()))
        self.assertEqual(payload(page), data)
        record = payload(page)['cases'][0]
        self.assertEqual(record['shifted']['geometry']['through'][2:4],
                         [[40, 30, 0], [40, 40, 0]])
        self.assertEqual(record['aligned']['journeys']['return']['cut_s'], 94)
        self.assertEqual(record['shifted']['journeys']['return']['resident'][-1], ['cut', 114])
        self.assertNotRegex(page, r'(?i)\b(src|href)\s*=|\b(fetch|import)\s*\(')
        self.assertIn("default-src 'none'", page)

    def test_inert_embedding(self):
        data = pairs.example()
        value = '</ScRiPt><script>alert(1)</script><!-- & \u2028'
        data['cases'][1]['shifted']['rejection'] = value
        page = atlas.render(data)
        self.assertNotIn(value, page)
        self.assertEqual(len(re.findall('</script>', page, re.I)), 2)
        self.assertEqual(payload(page), data)
        self.assertNotIn('innerHTML', page)

    def test_rejected_and_disconnected_only(self):
        data = pairs.example()
        data.update(demo=102, cases=data['cases'][1:], maps=[None, None])
        self.assertEqual(payload(atlas.render(data)), data)
        with self.assertRaises(ValueError):
            atlas.render(dict(data, maps=[]))

    def test_original_pixel_format(self):
        data = pairs.example()
        data['maps'][0] = background()
        self.assertEqual(payload(atlas.render(data))['maps'][0], background())


def background():
    # Exercise the original byte format without loading native terrain or routes.
    return pairs.baseline.map_data(dict(clay=None, terrain=dict(
        cols=2, rows=2, step_m=40, bed_cm=[-12, 244, 244, -12], water=[0, 0, 1, 0])))


@unittest.skipUnless(BROWSER, 'use --browser for headless interaction checks')
class Browser(unittest.TestCase):
    def check_page(self, data, checks, width=1340):
        binary = shutil.which('chromium') or shutil.which('google-chrome')
        self.assertTrue(binary, 'Chromium required for --browser')
        page = atlas.render(data)
        script = """
        <script>
        function check(ok, message) {
          if (!ok) throw Error(message)
        }
        const find = selector=>document.querySelector(selector)
        const all = selector=>[...document.querySelectorAll(selector)]
        const click = selector=>find(selector).click()
        const text = selector=>find(selector).textContent
        const chosen = side=>text('#'+side+' td button[aria-pressed=true]')
        const sameScale = ()=>check(find('#aligned g').getAttribute('transform')===
                                    find('#shifted g').getAttribute('transform'), 'scale')
        try {
        """ + checks + """
          check(document.body.scrollWidth<=innerWidth,'overflow')
          document.body.dataset.result='passed'
        } catch(e) {document.body.dataset.result=String(e)}
        </script>
        """
        OUT.mkdir(parents=True, exist_ok=True)
        with tempfile.TemporaryDirectory(dir=OUT) as temp:
            path = Path(temp) / 'probe.html'
            path.write_text(page.replace('</body>', script+'</body>'), encoding='utf-8')
            proc = subprocess.run([binary, '--headless', '--disable-gpu',
                                   '--disable-background-networking',
                                   '--user-data-dir='+str(path.parent/'profile'),
                                   f'--window-size={width},960', '--dump-dom', path.as_uri()],
                                  capture_output=True, text=True, timeout=30)
            self.assertEqual(proc.returncode, 0, proc.stderr[-500:])
            body = re.search(r'<body[^>]*>', proc.stdout)
            self.assertTrue(body, proc.stderr[-500:])
            self.assertIn('data-result="passed"', body.group())

    def test_trip_controls_and_maps(self):
        self.check_page(pairs.example(), """
        check(find('#seed').value==='100' && text('#origin').includes('Synthetic'),'demo')
        sameScale()
        check(!find('canvas') && all('article svg').length===2,'plain maps')
        check(find('#aligned svg').getBoundingClientRect().right <
              find('#shifted svg').getBoundingClientRect().left,'side by side')
        check(find('#shifted [data-kind=through]').getAttribute('points')===
              '20,30 30,30 40,30 40,40 50,40 60,40','actual bends')
        check(find('#shifted [data-kind=blind]').getAttribute('points')==='40,30 40,20','tail')
        check(all('#shifted [data-kind=selected]').length===3,'both approaches')
        check(text('#aligned .summary').includes('40 s saved') &&
              text('#shifted .summary').includes('20 s saved'),'within-arm savings')
        check(chosen('aligned')==='Cut · 90 s' && chosen('shifted')==='Cut · 110 s','out')
        click('#return')
        check(chosen('aligned')==='Cut · 94 s' && chosen('shifted')==='Cut · 114 s','back')
        click('#aligned tbody tr:last-child td:nth-child(3) button')
        check(chosen('shifted')==='Road · 136 s','unreported')
        check(find('#shifted [data-kind=selected]').getAttribute('points')===
              find('#shifted [data-kind=road]').getAttribute('points'),'road highlight')
        click('#shifted tbody tr:last-child td:last-child button')
        check(chosen('aligned')==='Cut · 94 s','reported')
        click('#shifted tbody tr:nth-child(2) td:last-child button')
        check(chosen('aligned')==='Road · 176 s','cart')
        const before=find('#aligned g').getAttribute('transform')
        click('#zoom')
        sameScale()
        check(before!==find('#aligned g').getAttribute('transform'),'focus')
        click('#zoom')
        click('#next')
        check(all('[data-kind=blind]').length===2 && !find('[data-kind=through]'),'blind')
        check(chosen('aligned')==='No route' && !find('[data-kind=selected]'),'unreachable')
        check(text('#shifted').includes('more than 300 cm') && !find('#shifted svg'),'offset')
        click('#next')
        check(!find('article svg') && !find('table') && text('#aligned').includes('no qualifying')
              && text('#shifted').includes('No placement attempted'),'no ridge')
        click('#prev')
        check(find('#seed').value==='101','back')
        """)

    def test_pixels_custom_costs_and_missing_links(self):
        data = pairs.example()
        data.update(synthetic=False, demo=47)
        record = data['cases'][0]
        record.update(seed=47, changed_links=['s_road', 's_west'])
        record['aligned']['tracks'].pop('s_road')
        record['aligned']['journeys']['outbound'].update(
            walker=[None, ['cut', 777], ['cut', 777]], cut_s=777, effect='opened', saving_s=None)
        record['shifted']['journeys']['outbound'].update(effect='unchanged', saving_s=0)
        data['maps'][0] = background()
        self.check_page(data, """
        check(find('#seed').value==='47' && text('#origin').includes('Terrain sample'),'real ID')
        check(all('canvas').length===2 && find('#aligned canvas').toDataURL()===
              find('#shifted canvas').toDataURL(),'shared terrain')
        const matrix=find('#aligned g').transform.baseVal[0].matrix
        const scale=find('#aligned g').transform.baseVal[1].matrix.a
        const pixel=(x,y)=>find('canvas').getContext('2d').getImageData(
               matrix.e+x*scale,matrix.f+y*scale,1,1).data
        check(pixel(40,0)[0]>pixel(0,0)[0]+30 && pixel(0,40)[2]>210,'height and water')
        check(chosen('aligned')==='Cut · 777 s' && text('#aligned .summary').includes('New crossing')
              && !text('#aligned .summary').includes('saved'),'supplied opening')
        check(text('#shifted .summary').includes('0 s saved'),'zero saving')
        check(text('#changes').includes('road, west approach'),'changed links')
        check(find('#aligned table').getBoundingClientRect().top===
              find('#shifted table').getBoundingClientRect().top,'aligned tables')
        """)

    def test_no_contacts_mobile(self):
        data = pairs.example()
        data.update(cases=data['cases'][1:], maps=[None, None], demo=102)
        self.check_page(data, """
        check(find('#seed').value==='102' && !find('table'),'rejected default')
        find('#seed').selectedIndex=0
        find('#seed').dispatchEvent(new Event('change'))
        check(text('#aligned').includes('No contact') && !find('canvas'),'no contacts')
        """, width=390)


if __name__ == '__main__':
    unittest.main()
