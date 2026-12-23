const assert=require('node:assert/strict'),fs=require('node:fs');
const html=fs.readFileSync(__dirname+'/environment.html','utf8');
const controls={}, document={getElementById(id){
 return controls[id]??={getContext(){return this},createImageData(w,h){return {data:new Uint8ClampedArray(w*h*4)}},
 putImageData(img){this.img=img.data;assert(img.data.every((v,k)=>k%4!==3||v===255))},
 getBoundingClientRect(){return {left:0,top:0,width:401,height:401}},
 fillRect(){},fillText(){},beginPath(){},arc(){},stroke(){}};
}};
new Function('document',html.split('<script>')[1].split('</script>')[0])(document);
const c=controls;
assert.equal(c.seed.value,'7');
assert.match(c.location.textContent,/25 km east · 24 km south/);
assert.match(c.lscore.textContent,/7.1 local/);
c.other.onclick();assert.match(c.lscore.textContent,/18.7 local/);
c.port.onclick();assert.match(c.lscore.textContent,/55.8 local/);
c.storm.onclick();assert.equal(c.right.value,'10');
c.oak.onclick();
for(let k=0;k<12;k++){
 c.left.value=String(k);c.left.onchange();
 if(process.argv[2])fs.writeFileSync(process.argv[2]+'/env'+k+'.rgba',c.a.img);
 assert(!c.rows.innerHTML.includes('NaN'));
}
c.b.onclick({clientX:401,clientY:401});assert.match(c.location.textContent,/50 km east/);
c.a.onkeydown({key:'ArrowLeft',preventDefault(){}});assert.match(c.location.textContent,/49.875 km east/);
c.seed.value='0';c.seed.onchange();assert.match(c.terrain.href,/region.html#0,49.875,50/);
console.log('Environmental atlas controls and raster checks passed');
c.oak.onclick();c.radius.value='3';c.radius.onchange();
assert.equal(c.area.textContent,'Within 3 km');
assert.match(c.rows.innerHTML,/Flood exposure<\/td><td>\d+<\/td><td>22.2/);
c.other.onclick();assert.match(c.rows.innerHTML,/Flood exposure<\/td><td>\d+<\/td><td>18.0/);
