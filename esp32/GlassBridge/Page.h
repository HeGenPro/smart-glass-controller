#pragma once
static const char PAGE[] PROGMEM = R"GLASS(<!doctype html>
<html lang="zh-CN"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1,viewport-fit=cover">
<meta name="theme-color" content="#123943"><title>雾化玻璃 · 本地控制</title>
<style>
*{box-sizing:border-box}body{margin:0;background:#eef3f1;color:#163b41;font:16px/1.6 system-ui,"Microsoft YaHei",sans-serif}
main{max-width:580px;margin:auto;padding:24px 18px}header,.row{display:flex;justify-content:space-between;align-items:center}
header{margin-bottom:16px}h1{font-size:22px;margin:0;letter-spacing:.02em}small,footer{font-size:13px;color:#49656b}
#link{font-size:13px;font-weight:600;color:#94432e}#link.ok{color:#116849}
.panel{padding:19px;border-radius:19px;background:#fff;margin:14px 0}
.status{background:linear-gradient(118deg,#163e49,#0b5556);color:white;position:relative;isolation:isolate;overflow:hidden}
.status:after{content:"";position:absolute;right:-40px;top:-80px;width:152px;height:224px;border:1px solid #b7ece94a;transform:rotate(32deg);background:#d0fffb10;box-shadow:0 0 0 22px #d0fffb0c,0 0 0 44px #d0fffb0c;z-index:-1}
.status small{color:#cce7e5}#output{font-size:40px;font-weight:640;margin:4px 0 6px}
#drive{padding:2px 8px;border:1px solid #c8f4ed70;border-radius:18px;font-size:12px}
#target{font-size:14px}h2{margin:0 0 13px;font-size:16px}
nav{display:grid;grid-template-columns:repeat(3,minmax(0,1fr));gap:8px}
button{min-height:55px;border:1px solid #b4cac7;border-radius:12px;background:#f3f8f7;font:inherit;color:#16494a;font-weight:650;touch-action:manipulation}
button[aria-pressed=true]{background:#087161;border-color:#087161;color:white}
button:enabled{cursor:pointer}button:disabled{opacity:.48}button:focus-visible{outline:3px solid #c78123}
#msg{margin:12px 0 0;font-size:14px;min-height:3.2em;color:#49656b}#msg.warn{color:#943b1e}
.metrics{display:grid;grid-template-columns:repeat(3,minmax(0,1fr));gap:16px 8px}
.metrics b{display:block;font-size:18px;font-variant-numeric:tabular-nums;overflow-wrap:anywhere}
footer{padding:0 4px 14px}#stamp{font-variant-numeric:tabular-nums}
</style></head><body>
<main>
<header><h1>雾化玻璃</h1><span id="link" role="status">连接中</span></header>
<section class="panel status"><div class="row"><small>Uno 逻辑输出</small><span id="drive">待确认</span></div>
<div id="output">—</div><div id="target">等待读取控制板状态</div></section>
<section class="panel"><h2>控制模式</h2>
<nav aria-label="切换模式"><button data-cmd="FOG" disabled>雾化</button>
<button data-cmd="CLEAR" disabled>透明</button><button data-cmd="AUTO" disabled>自动</button></nav>
<p id="msg" role="status">首次读取成功后可以操作。</p></section>
<section class="panel"><div class="row"><h2>环境读数</h2><small id="stamp">—</small></div>
<div class="metrics">
<div><small>温度 °C</small><b id="temp">—</b></div>
<div><small>湿度 %</small><b id="humidity">—</b></div>
<div><small>光照 ADC</small><b id="light">—</b></div>
<div><small>雨滴 ADC</small><b id="rain">—</b></div>
<div><small>紫外 ADC</small><b id="uv">—</b></div>
<div><small>控制序号</small><b id="seq">—</b></div>
</div></section>
<footer>仅供本地台架调试。逻辑输出来自 Uno 回报，无法确认实际透光状态。退出页面或断开热点后，Uno 仍按自身程序运行。</footer>
</main>
<script>
const $=id=>document.getElementById(id), controls=[...document.querySelectorAll('button')];
const labels={FOG:'雾化',CLEAR:'透明',AUTO:'自动'};
const reasons={MANUAL:'手动选择',STARTUP:'上电初始化',SENSOR:'传感器异常',UV:'紫外偏强',SUN:'强光干燥',RAIN:'雨天',HOT:'干热',DEFAULT:'默认规则'};
const errors={ORIGIN:'地址不匹配，请从热点地址重新打开。',SESSION:'会话已更新，请刷新页面。',MODE:'无效模式。',WAIT:'操作过快，请稍候。',NO_STATUS:'未收到 Uno 状态，请检查电源、串口和电平转换。',NO_ACK:'命令回执超时，执行结果待确认。请先核对状态，勿连续重试。'};
let busy=false,online=false,lastGood=0,nextAction=0,refreshId;
const fields=['temp','humidity','light','rain','uv','seq'];
function message(s,warn=false){$('msg').textContent=s;$('msg').className=warn?'warn':''}
function enable(){for(const b of controls)b.disabled=!online||busy||Date.now()<nextAction}
function render(d){
  online=!!d;
  $('link').className=d?'ok':'';
  $('link').textContent=d?'● 已连接 Uno':'○ 状态未确认';
  $('output').textContent=d?labels[d.output]:'—';
  $('drive').textContent=d?(d.enabled?'D6 已启用':'模拟输出'):'待确认';
  $('target').textContent=d?'目标 '+labels[d.target]+' · '+(d.pending?'等待切换 · ':'')+(reasons[d.reason]||d.reason):'等待新的有效回包';
  $('stamp').textContent=d?new Date().toLocaleTimeString('zh-CN',{hour12:false}):'—';
  for(const key of fields)$(key).textContent=d?(d[key]??'—'):'—';
  for(const b of controls)b.setAttribute('aria-pressed',String(!!d && d.mode===b.dataset.cmd));
  enable();
}
async function sync(cmd){
  if(busy||(cmd&&(!online||Date.now()<nextAction)))return;
  busy=true;clearTimeout(refreshId);enable();
  const stop=new AbortController(), timeout=setTimeout(()=>stop.abort(),3200);
  try{
    if(cmd)message('正在确认'+labels[cmd]+'指令…');
    const opts={cache:'no-store',signal:stop.signal,headers:{'X-Glass-Session':'__SESSION__'}};
    if(cmd){opts.method='POST';opts.headers['Content-Type']='text/plain';opts.body=cmd;}
    const reply=await fetch(cmd?'/api/mode':'/api/status',opts);
    const d=await reply.json();
    if(!reply.ok)throw new Error(d.error);
    if(d.ack!==(cmd||'STATUS')||(cmd&&d.mode!==cmd)||!labels[d.output]||!labels[d.mode])throw new Error('NO_ACK');
    lastGood=Date.now();render(d);
    if(cmd){nextAction=Date.now()+950; message('Uno 已确认'+labels[d.mode]+'模式，序号 '+d.seq+'。'+(d.pending?'保护间隔结束后再切换。':'请核对逻辑输出。'))}
    else if(d.pending)message('控制板正在等待切换，当前逻辑输出仍为'+labels[d.output]+'。');
    else if(d.reason==='SENSOR')message('传感器读数异常，自动模式暂时选择雾化。', true);
    else if(d.mode==='AUTO')message('自动模式按传感器读数调整。点“雾化”或“透明”可手动接管。');
    else message('手动'+labels[d.mode]+'模式。点“自动”可交回传感器控制。');
  }catch(e){
    render(null);message(errors[e.message]||(cmd?'连接中断，请先核对执行结果。':'连接中断，请确认手机仍连接玻璃热点。'),true)
  }finally{
    clearTimeout(timeout);busy=false;enable();setTimeout(enable,1000);
    refreshId=setTimeout(()=>sync(),1500);
  }
}
for(const b of controls)b.onclick=()=>sync(b.dataset.cmd);
setInterval(()=>{if(online&&Date.now()-lastGood>5000){render(null);message('状态已过期，等待重新连接。',true)}},500);
document.addEventListener('visibilitychange',()=>{if(!document.hidden){if(Date.now()-lastGood>5000)render(null);sync()}});
sync();
</script></body></html>)GLASS";
