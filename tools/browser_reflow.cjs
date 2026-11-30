/* Canvas resize, coverage AA and post-process pixel acceptance at 1x/2x DPI. */
const { chromium } = require('../ts/node_modules/playwright');
const assert = require('node:assert/strict');
const fs = require('node:fs');
(async () => {
 const browser = await chromium.launch({headless:true,args:['--no-sandbox','--enable-unsafe-swiftshader','--use-gl=angle','--use-angle=swiftshader']});
 try {
  for (const dpr of [1,2]) {
   const context=await browser.newContext({viewport:{width:1000,height:700},deviceScaleFactor:dpr});
   const page=await context.newPage(), errors=[];
   page.on('pageerror',e=>errors.push(String(e)));
   page.on('console',m=>{if(m.type()==='error') errors.push(m.text());});
   await page.goto(process.env.ESC_QA_URL || 'http://127.0.0.1:5173');
   await page.waitForFunction(()=>globalThis.escapade?.handle?.valid());
   assert.match(await page.title(),/ESCapade/);
   assert.ok(await page.locator('canvas').isVisible());
   assert.equal(await page.locator('vite-error-overlay').count(),0);
   await page.evaluate(bytes=>escapade.addFont(Uint8Array.from(bytes)), [...fs.readFileSync(`${__dirname}/../test/fonts/CJKFixture.otf`)]);
   await page.evaluate(()=>{
    escapade.stop();escapade.reset();escapade.write('\x1b[?25l');
    globalThis.qaText='Resize keeps this paragraph intact: e\u0301 and 界; shaded antialiased text. '.repeat(4);
    escapade.write(qaText);
   });
   for (const width of [360,640,270,640]) {
    await page.locator('canvas').evaluate((canvas,width)=>{canvas.style.width=width+'px';},width);
    await page.waitForFunction(width=>{
     const m=escapade.fontMetrics();return escapade.handle.cols()===Math.floor(Math.round(width*devicePixelRatio)/m.width);
    },width);
    const result=await page.evaluate(()=>{
     const term=escapade,cols=term.handle.cols();
     term.selectionBegin(0,0,1);
     term.selectionExtend(term.handle.rows()-1,cols-1);
     return term.selectionText().trimEnd();
    });
    assert.equal(result,await page.evaluate(()=>qaText.trimEnd()),'logical text survives canvas width '+width+' DPR '+dpr);
    await page.evaluate(()=>{escapade.selectionClear();escapade.handle.render();});
   }
   const pixels=await page.evaluate(()=>{
    const term=escapade, canvas=document.querySelector('canvas'),gl=canvas.getContext('webgl2');
    const read=()=>{term.handle.render();const p=new Uint8Array(canvas.width*canvas.height*4);gl.readPixels(0,0,canvas.width,canvas.height,gl.RGBA,gl.UNSIGNED_BYTE,p);return p;};
    term.reset();term.write('\x1b[?25l\x1b[38;2;255;255;255m\x1b[48;2;0;0;0m\x1b[2J'+qaText);
    term.setCustomShader('');const before=read();
    if(!term.setCustomShader('void mainImage(out vec4 c,in vec2 p){c=texture(iChannel0,p/iResolution.xy);}'))throw Error('shader failed');
    const after=read();let diff=0,gray=0;
    for(let i=0;i<before.length;i+=4){if(before[i]>2&&before[i]<253)gray++;for(let k=0;k<4;k++)if(before[i+k]!==after[i+k])diff++;}
    if(!term.setCustomShader('void mainImage(out vec4 c,in vec2 p){c=vec4(p.x/iResolution.x,iTime/4.,iResolution.z,1.);}'))throw Error('shader uniforms');
    term.handle.setTime(2);let p=read();const mid=(Math.floor(canvas.height/2)*canvas.width+Math.floor(canvas.width/2))*4;
    const sample=[...p.slice(mid,mid+4)];term.handle.setTime(0);p=read();const zero=p[mid+1];
    const error=gl.getError();term.setCustomShader('');term.handle.render();
    return {diff,gray,sample,zero,error};
   });
   assert.equal(pixels.diff,0,'identity shader preserves every pixel');assert.ok(pixels.gray>0,'gray AA edge coverage');
   assert.ok(pixels.sample[0]>=186&&pixels.sample[0]<=190);assert.ok(pixels.sample[1]>=186&&pixels.sample[1]<=190);
   assert.equal(pixels.sample[2],255);assert.equal(pixels.zero,0);assert.equal(pixels.error,0);
   if (process.env.ESC_QA_OUT) await page.screenshot({path:`${process.env.ESC_QA_OUT}/reflow-dpr${dpr}.png`});
   assert.deepEqual(errors,[]);
   console.log('PASS: browser page/console, canvas shrink/grow reflow, Unicode copy, grayscale AA, identical post pixels, resolution/time/color, DPR '+dpr,JSON.stringify(pixels));
   await context.close();
  }
 } finally {await browser.close();}
})().catch(e=>{console.error(e);process.exit(1)});
