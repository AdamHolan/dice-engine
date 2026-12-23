const assert=require('node:assert/strict'),fs=require('node:fs');
const html=fs.readFileSync(__dirname+'/forgetting.html','utf8'),controls={};
const document={getElementById(id){
    assert(html.includes('id="'+id+'"'));
    return controls[id]??={selectedIndex:id==='day'?3:0,value:'temporary'};
}};
const data=new Function('document',html.split('<script>')[1].split('</script>')[0]+';return report')(document);
assert.deepEqual(data,JSON.parse(fs.readFileSync(__dirname+'/forgetting.json')));
assert.match(controls.bars.innerHTML,/8,810 \/ 11,803/);
for(let i=0;i<9;i++)for(let j=0;j<7;j++)for(let k=0;k<4;k++)for(const arm of ['temporary','open','closed']){
    controls.layout.selectedIndex=i;
    controls.seed.selectedIndex=j;
    controls.day.selectedIndex=k;
    controls.arm.value=arm;
    controls.arm.onchange();
    assert(!/NaN|undefined|Infinity/.test(controls.values.innerHTML+controls.bars.innerHTML));
    assert.equal(controls.values.innerHTML.split('<tr>').length,7);
}
console.log('C8 viewer checks passed');
