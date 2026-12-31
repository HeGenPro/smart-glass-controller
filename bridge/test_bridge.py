"""在本目录执行 python -B -m unittest -v。只监听回环地址，不访问真实串口。"""
import http.client, json, threading, unittest
from pathlib import Path
from unittest.mock import patch
import bridge

class MockUSB:
    def __init__(self):
        self.sim = bridge.Demo()
        self.buf = []
        self.bad = False
    def reset_input_buffer(self):
        self.buf.clear()
    def write(self, msg):
        assert msg.endswith(b'\n')
        cmd=msg.decode('ascii').rstrip('\n')
        d=dict(self.sim.request(cmd))
        if self.bad and cmd!='STATUS':
            d['seq']+=1
        self.buf=[b'boot\n',b'{"ack":"FOG"}\n',json.dumps(dict(d,ack='')).encode()+b'\n',json.dumps(d).encode()+b'\n']
        return len(msg)
    def read_until(self,*a,**k):
        return self.buf.pop(0) if self.buf else b''

class BridgeTests(unittest.TestCase):
    def setUp(self):
        link=bridge.SerialLink.__new__(bridge.SerialLink)
        link.device=MockUSB()
        self.server=bridge.make_server('127.0.0.1',0,link)
        self.worker=threading.Thread(target=self.server.serve_forever,args=(.02,),daemon=True)
        self.worker.start()
    def tearDown(self):
        self.server.shutdown()
        self.server.server_close()
        self.worker.join()
    def call(self,cmd='STATUS',method='POST',path='/api',**headers):
        con=http.client.HTTPConnection(self.server.hostport,timeout=4)
        con.request(method,path,cmd,{'X-Glass-Key':self.server.key,'Content-Type':'text/plain',**headers})
        r=con.getresponse()
        b=r.read()
        con.close()
        return r.status,json.loads(b) if b.startswith(b'{') else b
    def test_command_round_trip(self):
        for i,cmd in enumerate(('STATUS','FOG','CLEAR','AUTO')):
            code,d=self.call(cmd)
            self.assertEqual((code,d['ack'],d['seq'],d['mode'],d['enabled']),(200,cmd,i,cmd if i else 'AUTO',False))
    def test_web_guards(self):
        self.assertEqual(self.call('FOG',**{'X-Glass-Key':'wrong'})[0],403)
        self.assertEqual(self.call('FOG',Origin='https://outside.invalid')[0],403)
        self.assertEqual(self.call('FOG',Host='outside.invalid')[0],403)
        self.assertEqual(self.call('BAD')[0],400)
        self.assertEqual(self.call('','GET')[0],404)
        self.assertEqual(self.call('','GET','/bridge.py')[0],404)
        self.assertEqual(self.call()[1]['seq'],0)
    def test_no_false_success(self):
        self.server.link.device.bad=True
        self.assertEqual(self.call('CLEAR')[0],503)
        self.assertEqual(self.call()[1]['seq'],1)
        with patch.object(self.server.link,'exchange',side_effect=TimeoutError()):
            self.assertEqual(self.call('FOG')[0],503)
    def test_pending(self):
        with patch('bridge.time.monotonic',return_value=0):
            demo=bridge.Demo()
            self.assertTrue(demo.request('FOG')['pending'])
        with patch('bridge.time.monotonic',return_value=3.1):
            self.assertEqual(demo.request('STATUS')['output'],'FOG')
    def test_address(self):
        self.assertTrue(bridge.private_ip('192.168.1.100'))
        self.assertFalse(bridge.private_ip('0.0.0.0'))
        self.assertFalse(bridge.private_ip('8.8.8.8'))
    def test_malformed_states(self):
        frame = bridge.Demo().request("STATUS")
        self.assertTrue(bridge.valid(frame))
        for changes in (
            {"target": "INVALID"}, {"mode": "FOG"}, {"reason": "MANUAL"},
            {"ack": "INVALID"}, {"humidity": 101}, {"temp": 81},
            {"light": 0.5}, {"rain": -2}, {"uv": True}, {"pending": True},
            {"uptime_ms": 2**32}, {"seq": -1}, {"enabled": 0},
        ):
            with self.subTest(changes=changes):
                self.assertFalse(bridge.valid({**frame, **changes}))

    def test_partial_and_oversized_frames(self):
        # 超长帧的尾段即使恰好能被解析，也不能成为本次查询的回执。
        link = self.server.link
        frame = bridge.Demo().request("STATUS")
        tail = json.dumps(dict(frame, seq=99)).encode() + b"\n"
        full = json.dumps(frame).encode() + b"\n"
        with patch.object(link.device, "read_until", side_effect=[
            b"x"*512, tail, full[:44], b"", full[44:]
        ]):
            self.assertEqual(link.request("STATUS"), frame)

    def test_uno_fixture(self):
        trace = Path(__file__).resolve().parents[1] / "esp32" / "uno_sample.jsonl"
        frames = [json.loads(line) for line in trace.read_text("utf8").splitlines()]
        self.assertEqual(len(frames), 18)
        for frame in frames:
            self.assertTrue(bridge.valid(frame), frame)

    def test_counter_wrap(self):
        self.server.link.device.sim.seq = (1 << 32) - 1
        self.assertEqual(self.call("FOG")[1]["seq"], 0)

if __name__=='__main__':
    unittest.main()
