const fs=require('node:fs'),assert=require('node:assert/strict');
const html=fs.readFileSync(__dirname+'/lasting.html','utf8');
const controls={};
const document={getElementById(id){
    assert(html.includes('id="'+id+'"'));
    return controls[id]??={value:id==='metric'?'bytes':'three',selectedOptions:[{textContent:'Bytes'}]};
}};
const data=new Function('document',html.split('<script>')[1].split('</script>')[0]+';return d')(document);
assert.deepEqual(data,JSON.parse(fs.readFileSync(__dirname+'/lasting.json')));
assert.match(controls.example.innerHTML,/1682/);
for(const policy of ['two','three','four'])for(const metric of ['bytes','lasting','dormant']){
    controls.policy.value=policy;
    controls.metric.value=metric;
    controls.metric.onchange();
    assert(!/NaN|undefined/.test(controls.plot.innerHTML+controls.summary.textContent));
    assert.equal(controls.plot.innerHTML.split('<polyline').length,4);
}
console.log('Reunion viewer passed');
