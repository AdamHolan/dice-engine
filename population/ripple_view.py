"""Render a self-contained comparison with native disclosure controls."""
import json
from pathlib import Path
from statistics import median

ROOT = Path(__file__).resolve().parent
NAMES = {'small':'8 held', 'large':'40 held', 'local':'40 spent here', 'export':'40 taken away'}
ACT = ['no activity','archive','expedition','lecture','supper','garden']
COLUMNS = [('ever','Ever changed'),('recent','Last 30 days'),('indirect','Other homes¹'),
           ('cash_changed','Cash differs'),('shortage_delta','Short days Δ'),
           ('recognition','Recognition'),('fixed_recognition','Fixed pairs')]


def table(samples):
    out = '<div><table><tr><th>Scenario</th><th>Day</th>'+''.join(
        f'<th>{label}</th>' for _,label in COLUMNS)+'</tr>'
    for case,title in NAMES.items():
        for i,day in enumerate(samples[0][case]['metrics']):
            out += '<tr>'+ (f'<th rowspan="5">{title}</th>' if not i else '')+f'<td>{day["day"]}</td>'
            for key,_ in COLUMNS:
                value = median(sample[case]['metrics'][i][key] for sample in samples)
                bar = min(100,100*value/30) if key in ('recent','ever','indirect','cash_changed') else 0
                out += f'<td style="--bar:{bar:.2f}%">{value}</td>'
            out += '</tr>'
    return out+'</table></div>'


def render(report):
    rows = sorted(report['rows'],key=lambda r:r['home'])
    html = """<!doctype html><html lang="en"><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Rushwick | The missing fee</title>
<style>
body{margin:3% auto;padding:0 3%;max-width:1060px;background:#f6f3e9;color:#1c3834;font:16px/1.5 system-ui}
h1,h2{font:normal 2.3em Georgia;margin:.5em 0}h2{font-size:1.6em}
details{border-top:1px solid #a8b4a6}summary{cursor:pointer;padding:10px 0;font-weight:600}
div{overflow:auto}table{width:100%;font-size:14px;border-collapse:collapse;background:#fffdf5;white-space:nowrap}
td,th{padding:5px 8px;text-align:right;border-bottom:1px solid #e3dfcf;font-variant-numeric:tabular-nums}
td{background:linear-gradient(to right,#bddcca var(--bar),transparent var(--bar))}
th{background:#224943;color:white}th[rowspan]{text-align:left;background:#e2e9dc;color:#224943}
aside{padding:1em;background:#e8dfc4;margin:1em 0}
</style>
<main><h1>The missing fee</h1>
Rushwick · 129 residents · 27 matched trials · 365 days
<aside>Start with household 19. Follow the fee that resident 87 would have paid to resident 50.
On day two, replacing just that fee restored resident 50’s lecture visit in a separate test.</aside>
<p>Each count compares a trial to its own no-theft history. Expand a household to inspect one case.
Green bars show people on a common scale of 0–30. Counts of changed choices refer to distinct people.
The last 30 days include the checkpoint and stop at day one.</p>
<p>¹ Other homes counts people who changed activities outside the victim’s household, also excluding the seller’s household when paid.
Short days Δ is the net change in days without enough for essentials, summed across residents.
Recognition counts directed differences in who remembers whom. Fixed pairs suppress replacement meetings.</p>
<details open><summary>Median of 27 trials</summary>"""
    html += table([row['trials'] for row in rows])+'</details><h2>Inspect a household</h2>'
    for row in rows:
        n = row['trials']['large']['metrics'][-1]['indirect']
        html += f"""<details><summary>House {row['home']} · {n} people outside the household changed activities with 40 held</summary>
        Population seed {row['seed']} · victim {row['victim']} · local seller {row['seller']}<ul>"""
        for case in ('small','large','local'):
            event = row['trials'][case]['first']
            text = 'No outside activity change'
            if event:
                a,b = event['actions']
                text = f"Day {event['day']}, resident {event['person']} in house {event['home']} · {ACT[a]} → {ACT[b]}"
            html += f'<li>{NAMES[case]} · {text}</li>'
        html += '</ul>'+table([row['trials']])+'</details>'
    return html+'</main></html>\n'


if __name__=='__main__':
    (ROOT/'ripple.html').write_text(render(json.loads((ROOT/'ripple.json').read_text())))
