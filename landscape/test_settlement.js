const assert = require('node:assert/strict');
const html = require('node:fs').readFileSync(__dirname+'/settlement.html','utf8');
const script = html.split('<script>')[1].split('</script>')[0];
const controls = {};
const canvas = {};
for (const op of 'fillRect strokeRect fillText strokeText beginPath arc fill moveTo lineTo stroke setLineDash'.split(' '))
    canvas[op] = () => {};
const document = {getElementById(id) {
    assert(html.includes('id="'+id+'"'));
    return controls[id] ??= {selectedIndex:0, checked:true, getContext:()=>canvas};
}};
const choose = new Function('document',script+';return choose')(document);
choose(3);
assert.match(controls.left.innerHTML,/access routes of H1, H2/);
controls.reset.onclick();
controls.plus.onclick();
assert.equal(controls.progress.textContent,'1 / 7');
controls.land.selectedIndex=3;
controls.land.onchange();
controls.finish.onclick();
choose(2);
assert.match(controls.summary.textContent,/437.4 m/);
console.log('C3 atlas controls passed');
