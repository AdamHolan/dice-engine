const assert=require('node:assert/strict');
const fs=require('node:fs');
const html=fs.readFileSync(__dirname+'/reopening.html','utf8');
const options=Array.from(html.matchAll(/<option value="(\w+)">([^<]+)<\/option>/g),m=>({value:m[1],textContent:m[2]}));
assert.equal(options.length,6);
const controls={};
const document={getElementById(id){
    assert(html.includes('id="'+id+'"'));
    return controls[id]??={selectedIndex:0,options,value:id==='day'?12:'bridges'};
}};
const data=new Function('document',html.split('<script>')[1].split('</script>')[0]+';return data')(document);
assert.deepEqual(data,JSON.parse(fs.readFileSync(__dirname+'/reopening.json')));
assert.match(controls.table.innerHTML,/1099/);
assert.match(controls.detail.textContent,/296/);
for(let i=0;i<9;i++)for(let s=0;s<7;s++)for(let j=0;j<13;j++){
    controls.layout.selectedIndex=i;
    controls.seed.selectedIndex=s;
    controls.day.value=j;
    controls.metric.value=options[j%6].value;
    controls.day.oninput();
    assert(!/NaN|undefined/.test(controls.plot.innerHTML+controls.table.innerHTML+controls.detail.textContent));
    assert.equal(controls.plot.innerHTML.split('<polyline').length,4);
}
console.log('C7 viewer checks passed');
