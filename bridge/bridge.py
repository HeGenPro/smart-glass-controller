"""手机 -> 本机 HTTP 网桥 -> USB 串口 -> GlassUno。仅用于可信隔离内网的短时台架实验。"""
from pathlib import Path
import argparse, hmac, ipaddress, json, secrets, socket, sys, threading, time
import tempfile, webbrowser
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

BASE = Path(__file__).resolve().parent

MODES = ('FOG', 'CLEAR', 'AUTO')
REASONS = ('MANUAL', 'STARTUP', 'SENSOR', 'UV', 'SUN', 'RAIN', 'HOT', 'DEFAULT')


def valid(d):
    """只接受 Uno 协议内自洽的状态，防止把调试文本或损坏的行误作控制回执。"""
    if not isinstance(d, dict) or d.get('mode') not in MODES or d.get('reason') not in REASONS:
        return False
    if d.get('ack') not in (*MODES, '', 'STATUS', 'ERROR'):
        return False
    if d.get('target') not in MODES[:2] or d.get('output') not in MODES[:2]:
        return False
    if any(type(d.get(k)) is not bool for k in ('enabled', 'pending')):
        return False
    if d['pending'] != (d['target'] != d['output']):
        return False
    if (d['mode'] != 'AUTO') != (d['reason'] == 'MANUAL'):
        return False
    if d['mode'] != 'AUTO' and d['target'] != d['mode']:
        return False
    if any(type(d.get(k)) is not int or not 0 <= d[k] < 2**32 for k in ('seq', 'uptime_ms')):
        return False
    for k in ('light', 'rain', 'uv'):
        if k not in d or (d[k] is not None and (type(d[k]) is not int or not 0 <= d[k] <= 1023)):
            return False
    for k, lo, hi in (('humidity', 0, 100), ('temp', -20, 80)):
        if k not in d or (d[k] is not None and (type(d[k]) not in (float, int) or not lo <= d[k] <= hi)):
            return False
    return True


class SerialLink:
    def __init__(self, port, baud=115200):
        import serial
        self.device = serial.Serial(port, baud, timeout=.2, write_timeout=.5)
        time.sleep(2.2)   # 部分 Uno 打开串口时会复位
    def close(self):
        self.device.close()
    def exchange(self, cmd, duration=1.4):
        self.device.reset_input_buffer()
        wire = (cmd+'\n').encode('ascii')
        if self.device.write(wire) != len(wire):
            raise OSError('写入不完整')
        end = time.monotonic()+duration
        # 逐段接收，超长行丢弃至 LF，避免截断后把尾段误认为独立回执。
        partial = bytearray()
        discard = False
        while time.monotonic() < end:
            chunk = self.device.read_until(b'\n', size=512)
            if not chunk:
                continue
            discard = discard or len(partial) + len(chunk) > 512
            if not discard:
                partial.extend(chunk)
            if not chunk.endswith(b'\n'):
                continue
            line = bytes(partial)
            partial.clear()
            if discard:
                discard = False
                continue
            try:
                data = json.loads(line.decode('ascii'))
            except (ValueError,UnicodeError,RecursionError):
                continue
            if valid(data) and data.get('ack') == cmd:
                return data
        raise TimeoutError('无匹配回执')
    def request(self, cmd):
        before = self.exchange('STATUS')
        if cmd == 'STATUS':
            return before
        result = self.exchange(cmd)
        if result['mode'] != cmd or result['seq'] != (before['seq']+1) % (1<<32):
            raise OSError('回执次序异常')
        return result

class Demo:
    """仅演示请求、回执和最小切换间隔，不代替固件自动算法。"""
    def __init__(self):
        self.mode, self.output, self.seq = 'AUTO','CLEAR',0
        self.last = self.boot = time.monotonic()
    def request(self, cmd):
        if cmd != 'STATUS':
            self.mode = cmd
            self.seq = (self.seq + 1) % (1 << 32)
        target = 'FOG' if self.mode == 'FOG' else 'CLEAR'
        t = time.monotonic()
        if target != self.output and t-self.last >= 3:
            self.output, self.last = target, t
        return dict(ack=cmd,seq=self.seq,mode=self.mode,target=target,output=self.output,
                    pending=self.output!=target,enabled=False,uptime_ms=int(1000*(t-self.boot)) % (1 << 32),
                    reason='DEFAULT' if self.mode=='AUTO' else 'MANUAL',
                    humidity=58,temp=24.8,light=410,rain=720,uv=310)
    def close(self):
        pass

class Handler(BaseHTTPRequestHandler):
    def log_message(self,*args):
        pass  # 不记录请求路径、令牌或设备状态
    def setup(self):
        super().setup()
        self.connection.settimeout(4)
    def reply(self, code, data):
        if isinstance(data,bytes):
            kind='text/html'
        else:
            data = json.dumps(data,ensure_ascii=False,allow_nan=False).encode()
            kind='application/json'
        self.send_response(code)
        self.send_header('Content-Type',kind+'; charset=utf-8')
        self.send_header('Cache-Control','no-store')
        self.send_header('Referrer-Policy','no-referrer')
        self.send_header('X-Content-Type-Options','nosniff')
        self.send_header('Content-Security-Policy',"default-src 'none'; style-src 'unsafe-inline'; script-src 'unsafe-inline'; connect-src 'self'; frame-ancestors 'none'; base-uri 'none'")
        self.send_header('Content-Length',str(len(data)))
        self.end_headers()
        self.wfile.write(data)
    def allowed(self):
        expected = self.server.hostport
        return self.headers.get('Host') == expected and self.headers.get('Origin','http://'+expected) == 'http://'+expected
    def do_GET(self):
        if self.path == '/' and self.allowed():
            return self.reply(200,self.server.panel)
        self.reply(404,{})
    def do_POST(self):
        s=self.server
        size=self.headers.get('Content-Length','')
        # 命令仅 3–6 字节，不接收分块或重复长度。任何早退都要消费小请求以便可靠返回。
        if size not in ('3','4','5','6') or len(self.headers.get_all('Content-Length', [])) != 1 or self.headers.get('Transfer-Encoding'):
            return self.reply(400,{'error':'请求无效'})
        body=self.rfile.read(int(size))
        if self.path != '/api' or not self.allowed() or not hmac.compare_digest(
            self.headers.get('X-Glass-Key','').encode('utf-8'),s.key.encode('ascii')):
            return self.reply(403,{'error':'请重新扫码连接'})
        if len(body) != int(size) or self.headers.get_content_type()!='text/plain':
            return self.reply(400,{'error':'请求无效'})
        cmd=body.decode('ascii','replace')
        if cmd not in MODES+('STATUS',):
            return self.reply(400,{'error':'命令无效'})
        if not s.lock.acquire(timeout=.25):
            return self.reply(409,{'error':'设备忙，请稍后查看状态'})
        try:
            d = s.link.request(cmd)
            self.reply(200,dict(d,demo=isinstance(s.link,Demo)))
        except (OSError,ValueError):
            self.reply(503,{'error':'未确认，请检查串口与供电。状态未知，未自动重发'})
        finally:
            s.lock.release()

def make_server(host, port, link):
    server=ThreadingHTTPServer((host,port),Handler)
    server.hostport='%s:%s'%server.server_address
    server.link,server.lock=link,threading.Lock()
    server.key=secrets.token_urlsafe(24)
    server.panel=(BASE/'panel.html').read_bytes()
    return server

def private_ip(addr):
    return any(ipaddress.ip_address(addr) in ipaddress.ip_network(net)
               for net in ('10.0.0.0/8','172.16.0.0/12','192.168.0.0/16'))

def pairing(url, folder, demo):
    import qrcode
    qr=qrcode.QRCode(border=4,box_size=6)
    qr.add_data(url)
    qr.make(fit=True)
    a=qr.get_matrix()
    path=''.join('M%d %dh1v1h-1z'%(x,y) for y,row in enumerate(a) for x,b in enumerate(row) if b)
    page=Path(folder)/'connect.html'
    page.write_text(f"""<!doctype html><html lang=zh-CN><meta charset=utf-8><title>配对 · 玻璃控制</title>
<style>body{{background:#f0f5f4;color:#153d3a;text-align:center;font:16px/1.7 'Microsoft YaHei'}}main{{background:white;max-width:520px;margin:6vh auto;padding:30px;border-radius:20px}}a{{color:#067062}}svg{{max-width:310px;width:90%}}</style>
<main><b>GLASS LAB　 /　{'模拟演示' if demo else 'USB 串口'}</b><h1>手机连接同一可信 Wi-Fi 后扫码</h1>
<svg viewBox="0 0 {len(a)} {len(a)}" shape-rendering="crispEdges"><path d="{path}"/></svg>
<p><a href="{url}">在本机打开控制面板 ↗</a></p>二维码含临时密钥，请勿分享。<br>关闭终端后失效。手机连不上时先查网络隔离。<br>仅限低压台架，不能确认真实透光状态。</main></html>""",encoding='utf8')
    return page

def choose_host():
    ips=list(dict.fromkeys(ip for ip in socket.gethostbyname_ex(socket.gethostname())[2] if private_ip(ip)))
    for i,ip in enumerate(ips,1):
        print(f'  {i}   {ip}')
    print('仅选择可信 Wi-Fi 对应的 IPv4，勿选虚拟网卡。回车仅本机。')
    value=input('输入编号或本机局域网 IPv4 > ').strip()
    if value.isdigit() and 1<=int(value)<=len(ips):
        return ips[int(value)-1]
    if not value:
        return '127.0.0.1'
    return value

def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--host',default='127.0.0.1',help='本机私网 IPv4 或 ask 交互选择')
    p.add_argument('--port',type=int,default=8787)
    p.add_argument('--serial',help='COM 口或 ask；省略只演示')
    p.add_argument('--no-browser', action='store_true', help='仅输出本地入口，不自动打开浏览器')
    args=p.parse_args()
    if not 0 <= args.port <= 65535:
        p.error('端口须为 0 至 65535，0 表示自动分配')
    host=choose_host() if args.host=='ask' else args.host
    if host!='127.0.0.1' and not private_ip(host):
        p.error('只支持本机或指定的局域网 IPv4 地址')
    if args.serial is not None or host != '127.0.0.1':
        try:
            if host != '127.0.0.1':
                import qrcode
            if args.serial is not None:
                from serial.tools import list_ports
        except ImportError as e:
            p.error(f'缺少依赖 {e.name}，请在 bridge 目录执行 python -m pip install -r requirements.txt')
    if args.serial == 'ask':
        ports = {item.device for item in list_ports.comports()}
        if not ports:
            p.error('没有检测到串口，请连接独立的 Uno 实验板后重试')
        for name in sorted(ports):
            print(name)
        args.serial = input('输入 Uno 对应端口 > ').strip()
        if args.serial not in ports:
            p.error('未选中上方列出的串口')
    if args.serial is not None and not args.serial.strip():
        p.error('未指定串口')
    link=SerialLink(args.serial) if args.serial else Demo()
    try:
        data=link.request('STATUS')
        print('【模拟演示】' if not args.serial else '【Uno 已应答】', '允许 D6 输出' if data['enabled'] else '未启用 D6 驱动')
        with make_server(host,args.port,link) as s, tempfile.TemporaryDirectory(prefix='GlassLab-') as temp:
            url='http://'+s.hostport+'/#'+s.key
            if host=='127.0.0.1':
                print('仅本机浏览器可访问')
                entry=url
            else:
                entry=pairing(url,temp,not args.serial).as_uri()
                print('仅在可信局域网临时使用，请勿共享配对页或链接。')
            print(entry,'\n按 Ctrl+C 退出。断开网页不会复位 Uno 的手动模式。')
            if not args.no_browser:
                webbrowser.open(entry)
            s.serve_forever()
    finally:
        link.close()
if __name__=='__main__':
    try:
        main()
    except KeyboardInterrupt:
        print('已停止')
    except (OSError,ValueError) as e:
        print('启动失败，请检查端口、地址或新版固件。',e)
        sys.exit(1)

