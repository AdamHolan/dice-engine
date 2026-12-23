const assert = require('node:assert/strict');
const html = require('node:fs').readFileSync(__dirname+'/rings.html','utf8');
const controls = {};
const document = {getElementById(id) {
    assert(html.includes('id="'+id+'"'));
    return controls[id] ??= {selectedIndex:0};
}};
new Function('document',html.split('<script>')[1].split('</script>')[0])(document);
assert.match(controls.original.innerHTML,/45–71 m/);
for(let i=0;i<3;i++){
    controls.forest.selectedIndex=i;
    controls.rule.selectedIndex=i;
    for(let j=0;j<102;j++){
        controls.next.onclick();
        for(const k of ['original','free']){
            const svg=controls[k].innerHTML;
            assert.equal(svg.split('<rect ').length,8);
            assert(!svg.includes('NaN'));
        }
    }
}
console.log('Ring viewer controls passed');
