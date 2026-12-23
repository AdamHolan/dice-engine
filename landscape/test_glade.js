const fs=require('node:fs'),assert=require('node:assert/strict');
const controls={},document={getElementById(id){
 return controls[id]??={value:'0',selectedIndex:0,checked:true,getContext(){return this},
 getBoundingClientRect(){return {left:0,top:0,width:500,height:500}},
 setAttribute(){},fillRect(){},strokeRect(){},arc(){},stroke(){},fill(){},beginPath(){},
 moveTo(){},lineTo(){},fillText(){},strokeText(){}};
}};
const script=fs.readFileSync(__dirname+'/glade.html','utf8').split('<script>')[1].split('</script>')[0];
const {choose,survey}=new Function('document',script+';return {choose,survey}')(document);
const c=controls;
assert.match(c.summary.innerHTML,/1.17 ha/);
assert.match(c.spot.innerHTML,/14.68 m/);
c.stand.onclick();
for(let k=0;k<3;k++){
 c.variant.value=k;c.variant.onchange();
 assert.equal(atob(survey.maps[k].raw).length,401*401*12);
 choose(0);assert.match(c.place.textContent,/H1 ·/);
 choose(20);assert.match(c.place.textContent,/F14 ·/);
 c.bank.onclick();assert.match(c.spot.innerHTML,/Bank/);
 for(let j=0;j<4;j++){c.layer.selectedIndex=j;c.layer.onchange();assert(c.legend.textContent)}
}
c.oak.onclick();c.map.onclick({clientX:250,clientY:250});
assert.match(c.spot.innerHTML,/25.750 E/);
c.map.onkeydown({key:'ArrowUp',preventDefault(){}});
assert.match(c.spot.innerHTML,/20.495 S/);
console.log('Glade atlas controls and packed data passed');
