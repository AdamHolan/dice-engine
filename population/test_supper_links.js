const assert=require('node:assert/strict');
const fs=require('node:fs');
const html=fs.readFileSync(__dirname+'/supper_links.html','utf8');
const controls={};
const document={getElementById(id){
    assert(html.includes('id="'+id+'"'));
    return controls[id]??={selectedIndex:0,value:({mix:'mixed',rule:'shared',metric:'news'})[id]};
}};
const data=new Function('document',html.split('<script>')[1].split('</script>')[0]+';return data')(document);
assert.deepEqual(data,JSON.parse(fs.readFileSync(__dirname+'/supper_links.json')));
assert.match(controls.site.innerHTML,/H3, H5/);
for(let i=0;i<8;i++){
    controls.layout.selectedIndex=i;
    for(const rule of ['shared','fast'])for(const mix of ['mixed','only'])for(const metric of ['news','links']){
        Object.assign(controls.rule,{value:rule});
        controls.mix.value=mix;
        controls.metric.value=metric;
        for(let seed=0;seed<7;seed++){
            controls.seed.selectedIndex=seed;
            controls.seed.onchange();
            for(const pane of ['left','right']){
                const text=controls[pane].innerHTML;
                assert(!/NaN|undefined/.test(text));
                assert.equal(text.split('<td ').length-1,i<6?49:81);
            }
        }
    }
}
console.log('C6 viewer checks passed');
