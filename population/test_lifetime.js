const fs=require('node:fs'),assert=require('node:assert/strict');
const html=fs.readFileSync(__dirname+'/lifetime.html','utf8');
const controls={};
const document={getElementById(id){
 assert(html.includes('id="'+id+'"'));
 return controls[id]??={value:({model:'cap32',year:80,world:'settled'})[id]};
}};
const data=new Function('document',html.split('<script>')[1].split('</script>')[0]+';return data')(document);
assert.deepEqual(data,JSON.parse(fs.readFileSync(__dirname+'/lifetime.json')));
assert.match(controls.rows.innerHTML,/98.2%/);
for(const world of Object.keys(data))for(const model of Object.keys(data[world].series).slice(1))for(let year=1;year<=80;year++){
 controls.world.value=world;controls.model.value=model;controls.year.value=year;
 controls.year.oninput();
 assert(!/NaN|undefined/.test(controls.rows.innerHTML+controls.graph.innerHTML+controls.labels.innerHTML));
 assert.equal(controls.rows.innerHTML.split('<tr ').length,8);
}
console.log('Lifetime viewer passed');
