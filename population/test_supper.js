const assert=require('node:assert/strict');
const fs=require('node:fs');
const html=fs.readFileSync(__dirname+'/supper.html','utf8');
const controls={};
const document={getElementById(id){
    assert(html.includes('id="'+id+'"'));
    return controls[id]??={selectedIndex:0,value:'demand',innerHTML:''};
}};
const data=new Function('document',html.split('<script>')[1].split('</script>')[0]+';return data')(document);
assert.deepEqual(data,JSON.parse(fs.readFileSync(__dirname+'/supper.json','utf8')));
assert.match(controls.results.innerHTML,/462.5 visits/);
for(let i=0;i<8;i++){
    controls.layout.selectedIndex=i;
    for(const mode of Object.keys(data[i].cases)){
        controls.mode.value=mode;
        for(let s=0;s<=6;s++){
            controls.seed.selectedIndex=s;
            controls.seed.onchange();
            assert(!/NaN|undefined/.test(controls.map.innerHTML+controls.homes.innerHTML+controls.results.innerHTML));
            assert.equal(controls.map.innerHTML.split('<rect ').length-1,i<6?7:9);
        }
    }
}
console.log('C5 viewer checks passed');
