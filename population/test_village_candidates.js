const fs = require('node:fs'), vm = require('node:vm'), assert = require('node:assert/strict');
const script = fs.readFileSync(__dirname+'/village_candidates.html','utf8').split('<script>')[1].split('</script>')[0];
const nodes = {};
const el = id => nodes[id] ??= {
    children:[], selectedIndex:0, add(){}, appendChild(b){this.children.push(b)},
    getContext(){return new Proxy({}, {get:()=> (...args)=> {
        for (const x of args) if(typeof x==='number') assert(Number.isFinite(x));
    }})}
};
Object.assign(el('map'),{width:1500,height:1080,getBoundingClientRect:()=>({width:1500,height:1080,left:0,top:0})});
const context = vm.createContext({document:{getElementById:el,createElement:()=>({setAttribute(){}})},Option:function(){}});
vm.runInContext(script,context);
assert.equal(el('title').textContent,'Terrain 5');
const buttons=el('seeds').children;
assert.deepEqual(buttons.filter(b=>b.disabled).map(b=>b.textContent),[3]);
for(const button of buttons.filter(b=>!b.disabled)){
    button.onclick();
    const [clientX,clientY]=vm.runInContext('project(r.run.history[0].site)',context);
    el('map').onclick({clientX,clientY});
    assert.equal(el('home').value,1);
    assert.match(el('details').innerHTML,/IDs 0–4/);
    for(const closed of [true,false]){
        el('closed').checked=closed;
        el('wide').checked=closed;
        el('routes').selectedIndex=closed?2:0;
        el('routes').onchange();
        assert(el('overview').innerHTML.includes(closed?'Closure':'Baseline'));
    }
}
console.log('Village atlas controls passed');
