const assert=require('node:assert/strict');
const html=require('node:fs').readFileSync(__dirname+'/founding_day.html','utf8');
const controls={};
const document={getElementById(id){
    assert(html.includes('id="'+id+'"'));
    return controls[id]??={selectedIndex:0};
}};
const choose=new Function('document',html.split('<script>')[1].split('</script>')[0]+';return choose')(document);
assert.match(controls.detail.innerHTML,/H2 · 10 residents/);
assert.match(controls.detail.innerHTML,/45.0/);
for(let i=0;i<4;i++){
    controls.forest.selectedIndex=i;
    controls.forest.onchange();
    for(let s=0;s<=12;s++){
        controls.seed.selectedIndex=s;
        controls.seed.onchange();
        for(let h=1;h<=(i===3?9:7);h++){
            choose(h);
            assert(!/NaN|undefined/.test(controls.detail.innerHTML+controls.bars.innerHTML));
        }
    }
}
console.log('Founding day viewer passed');
