// Optional UI integration tests. Run Tools/demo.py first. Requires Node.js and Playwright.
const { chromium } = require('playwright');
const assert = require('node:assert/strict');
const { execFileSync } = require('node:child_process');
const { mkdirSync, readFileSync, existsSync } = require('node:fs');
const { resolve,join } = require('node:path');
const { pathToFileURL } = require('node:url');
const root = resolve(__dirname, '..');
const screenshots = join(root, 'Build', 'UI');
const app = join(root, 'Build', 'Host', 'http_demo' + (process.platform === 'win32'?'.exe':''));
const offline = pathToFileURL(join(root,'Docs','离线演示.html')).href;
const edge = 'C:/Program Files (x86)/Microsoft/Edge/Application/msedge.exe';
const browserPath = process.env.TEST_BROWSER || (existsSync(edge)?edge:undefined);
mkdirSync(screenshots,{recursive:true});

async function exercise(browser,width,online) {
  const ctx = await browser.newContext({ viewport:{ width, height:844 }, acceptDownloads:true, locale:'zh-CN' });
  const page = await ctx.newPage();
  const errors = [], calls = [];
  page.setDefaultTimeout(6500);
  page.on('pageerror',e=>errors.push(e.message));
  let mode='';
  // Bind only to loopback on a random port. Send the exact C-generated
  // HTTP/1.0 bytes, including the header, CSV contents and connection close.
  const server=require('node:net').createServer(socket=>{
    let head='';
    socket.setTimeout(5000,()=>socket.destroy());
    socket.on('error',err=>{if(!['ECONNRESET','EPIPE'].includes(err.code))errors.push(err.message)});
    socket.on('data',function receive(chunk) {
      head+=chunk.toString('ascii');
      if(head.length>8192){socket.destroy();return}
      if(!head.includes('\r\n\r\n'))return;
      socket.removeListener('data',receive);
      const url=head.split(' ')[1];
      if(!/^\/[a-zA-Z0-9_.\/?&=]*$/.test(url)){socket.destroy();return}
      calls.push(url);
      socket.end(execFileSync(app,[url,mode],{windowsHide:true}));
    });
  });
  if(online)await new Promise(resolve=>server.listen(0,'127.0.0.1',resolve));
  try {
  await page.route('**/*',async route=>{
    const u=new URL(route.request().url());
    if(u.protocol==='file:' || (online && u.hostname==='127.0.0.1'))return route.continue();
    errors.push('Unexpected network: '+u.hostname);return route.abort();
  });
  const text = id=>page.locator(id).innerText();
  const capture=async name=>{
    const scroll=await page.evaluate(()=>document.documentElement.scrollWidth);
    assert.ok(scroll<=width,'overflow '+name+' @'+width+' -> '+scroll);
    await page.screenshot({path:join(screenshots,name+'-'+width+'.png'),fullPage:true});
  };
  await page.goto(online?'http://127.0.0.1:'+server.address().port+'/':offline);
  await page.waitForFunction(()=>document.querySelector('#title').textContent.includes('已签收'));
  assert.equal(await page.isVisible('#preview'),!online);
  assert.match(await text('#fixState'),/回放/);
  await capture('home');
  await page.click('#toHistory');
  await page.waitForSelector('button[data-wave]');
  assert.equal(await page.locator('.evt').count(),5);
  assert.equal(await page.locator('#order option').count(),3);
  await page.click('[data-wave="1"]');
  await page.waitForSelector('#plot svg');
  assert.match(await text('#waveSummary'),/298 \/ 301.*280 至 300 ms/);
  assert.match(await text('#sample'),/0 ms.*2670 mg/);
  await page.locator('#cursor').evaluate(e=>{e.value='129';e.dispatchEvent(new Event('input'))});
  assert.match(await text('#sample'),/290 ms.*缺样/);
  await capture('wave');
  const download=async (selector,file)=>{
    const pending=page.waitForEvent('download');
    await page.locator(selector).click();
    const path=await (await pending).path();
    assert.deepEqual(readFileSync(path),readFileSync(join(root,'Docs','模拟数据','demo_0003_'+file+'.csv')));
  };
  await download('#waveExport a','wave');
  await download('#exports a:first-child','events');
  await download('#exports a:last-child','positions');
  await page.click('#closeWave');
  assert.equal(await page.isVisible('#wavePanel'),false);
  await page.selectOption('#order','2');
  await page.waitForSelector('#events .evt');
  assert.match(await text('#events'),/无有效定位/);
  await page.selectOption('#order','1');
  await page.click('[data-wave="1"]');
  await page.waitForSelector('#plot svg');
  assert.match(await text('#waveSummary'),/301 \/ 301.*完整/);
  await page.click('[data-tab="diag"]');
  await page.waitForSelector('#load tr');
  assert.equal(await page.locator('#load tr').count(),4);
  await capture('diag');
  await download('#diagnosticsExport a','diagnostics');
  if(online) {
    await page.click('[data-tab="home"]');
    await page.waitForSelector('#reload:enabled');
    mode='busy';
    await page.click('#reload');
    await page.waitForSelector('#notice');
    assert.match(await text('#title'),/已签收/);
    mode='invalid';
    await page.click('#reload');
    await page.waitForFunction(()=>document.querySelector('#fixState').innerText.includes('定位无效'));
    assert.doesNotMatch(await text('#position'),/31\.23/);
    mode='empty';
    await page.click('[data-tab="history"]');
    await page.waitForFunction(()=>document.querySelector('#order').textContent.includes('暂无运单'));
    assert.equal(await page.locator('#events .evt').count(),0);
    assert.equal(await page.isVisible('#wavePanel'),false);
  }
  assert.deepEqual(errors,[]);
  console.log('PASS UI',width,online?'MCU response adapter':'offline',calls.length+' HTTP requests');
  } finally {
    await ctx.close();
    if(online)server.close();
  }
}

(async()=>{
  const browser=await chromium.launch({executablePath:browserPath,headless:true});
  try {
    console.log('Chromium',browser.version());
    for (const w of [320,390,768,1280]) await exercise(browser,w,w===768||w===390);
  } finally { await browser.close() }
})().catch(e=>{console.error(e);process.exitCode=1});
