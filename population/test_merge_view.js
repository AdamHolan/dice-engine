const assert=require('node:assert/strict'),fs=require('node:fs');
const html=fs.readFileSync(__dirname+'/merge_audit.html','utf8'),controls={};
const document={getElementById(id){
    assert(html.includes('id="'+id+'"'));
    return controls[id]??={selectedIndex:0,value:30};
}};
const data=new Function('document',html.split('<script>')[1].split('</script>')[0]+';return data')(document);
for(const k of ['legacy','scale','boundary'])assert.deepEqual(data[k],JSON.parse(fs.readFileSync(__dirname+'/merge_'+k+'.json')));
assert.match(controls.estimate.textContent,/412.2 MB/);
for(let i=0;i<=data.scale.length;i++)for(const days of [0,30,180,255]){
    controls.size.selectedIndex=i;
    controls.days.value=days;
    controls.days.oninput();
    for(const k of ['time','parts','ram','estimate','chart'])assert(!/NaN|undefined|Infinity/.test(JSON.stringify(controls[k])));
    assert.equal(controls.chart.innerHTML.split('<rect ').length,31);
}
console.log('Merge audit viewer checks passed');
