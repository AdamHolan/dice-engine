const summaries = data.sweep
const descriptions = {
  useful:'Clearing saved walking time or opened the first route.',
  detour:'Useful through paths longer than the minimum grid distance between mouths.',
  connected:'Mouths connected, regardless of travel benefit.',
  parallel:'Straight drives on adjacent rows with overlapping east–west ranges.',
  blind_paths:'Dead ends, including extensions beyond a junction. A hill can have several.',
  median_inward_m:'Net progress toward the opposite column for 182 crews per placement.'
}
function chart() {
  const field = $('metric').value
  const values = summaries.map(r => placements.map(k => r.metrics[k][field]))
  const peak = Math.max(1,...values.flat())
  const height = matchMedia('(max-width:700px)').matches ? 22 : 42
  const group = $('chart')
  group.replaceChildren()
  for (const [i,r] of summaries.entries()) {
    const btn = element(group,'button')
    const [a,b] = values[i]
    btn.setAttribute('aria-label','Penalty '+r.cost+', aligned '+a+', staggered '+b)
    for (const v of [a,b]) {
      const bar = element(btn,'span',String(v))
      element(bar,'i').style.height = height*v/peak+'px'
    }
    element(btn,'strong',r.cost.toLocaleString('en-US'))
    btn.setAttribute('aria-pressed',String(r.cases===data.cases))
    btn.onclick = () => {
      data.cases = r.cases
      for (const node of group.children) node.setAttribute('aria-pressed',String(node===btn))
      draw()
    }
  }
  $('caption').textContent = 'Select a penalty to update both maps. '+descriptions[field]
}
$('metric').onchange=chart
matchMedia('(max-width:700px)').addEventListener('change',chart)
data.cases = summaries.find(r=>r.cost===1000).cases
chart()
draw()
