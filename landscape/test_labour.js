const fs=require('node:fs'),assert=require('node:assert/strict');
const controls={},document={getElementById(id){return controls[id]??={value:'0'}}};
const script=fs.readFileSync(__dirname+'/labour.html','utf8').split('<script>')[1].split('</script>')[0];
const pick=new Function('document',script+';return pick')(document),c=controls;
assert.match(c.limits.textContent,/3 of 3/);
c.harvest_days.value='14';c.harvest_days.oninput();
assert.match(c.limits.textContent,/0 of 3/);
pick(5);assert.match(c.limits.textContent,/3 of 3/);
c.stress.value='1';c.stress.onchange();assert.match(c.limits.textContent,/0 of 3/);
c.reset.onclick();
for(let k=0;k<6;k++){
 c.seed.value=k%3;c.radius.value=k%4;c.pool.value=k%2;c.year.value=k%2;c.stress.value=k%3;
 pick(k);assert(!c.rows.innerHTML.includes('NaN'));
}
console.log('Crew dashboard and harvest window checks passed');
