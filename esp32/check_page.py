"""用模拟 HTTP 响应检查 Page.h 原网页，无需联网控制真实设备。"""
import json
from pathlib import Path
from playwright.sync_api import sync_playwright

BASE = Path(__file__).resolve().parent
source = (BASE / "GlassBridge/Page.h").read_text(encoding="utf-8")
page_src = source.split('R"GLASS(', 1)[1].split(')GLASS"', 1)[0].replace('__SESSION__', 'demo')
trace = (BASE / "uno_sample.jsonl").read_text(encoding="utf-8")
live = json.loads(trace.splitlines()[14])  # 默认自动，输出透明
fault = None
posts = []
errors = []


def respond(route):
    global live
    req = route.request
    path = req.url.removeprefix('http://127.0.0.1:49212')
    if path == '/':
        return route.fulfill(status=200, content_type='text/html; charset=utf-8', body=page_src)
    if path not in ('/api/status', '/api/mode'):
        return route.abort()
    assert req.headers['x-glass-session'] == 'demo'
    if fault:
        return route.fulfill(status=503, json={'error': fault})
    if path == '/api/status':
        assert req.method == 'GET'
        return route.fulfill(json={**live, 'ack': 'STATUS'})
    assert req.method == 'POST' and req.headers['content-type'] == 'text/plain'
    command = req.post_data
    assert command in ('FOG', 'CLEAR', 'AUTO')
    posts.append(command)
    target = command if command != 'AUTO' else 'CLEAR'
    live.update(mode=command, target=target, ack=command,
                pending=live['output'] != target, seq=live['seq'] + 1,
                reason='MANUAL' if command != 'AUTO' else 'DEFAULT')
    route.fulfill(json=live)


with sync_playwright() as p:
    browser = p.chromium.launch(channel='msedge', headless=True)
    page = browser.new_page(viewport={'width': 375, 'height': 812}, is_mobile=True, has_touch=True)
    page.set_default_timeout(7000)
    page.on('pageerror', lambda err: errors.append(str(err)))
    page.route('**/*', respond)
    page.goto('http://127.0.0.1:49212/')
    page.locator('#link.ok').wait_for()
    assert page.locator('#output').inner_text() == '透明'
    assert page.locator('#drive').inner_text() == '模拟输出'
    for command in ['FOG', 'CLEAR', 'AUTO']:
        page.locator(f'[data-cmd={command}]').click()
        page.locator(f'[data-cmd={command}][aria-pressed=true]').wait_for()
        if command == 'FOG':
            assert page.locator('#output').inner_text() == '透明'
            assert '等待切换' in page.locator('#target').inner_text()
    assert posts == ['FOG', 'CLEAR', 'AUTO']
    fault = 'NO_STATUS'
    page.locator('#msg.warn').wait_for()
    assert page.locator('button:disabled').count() == 3
    assert page.locator('#output').inner_text() == '—'
    assert page.locator('#temp').inner_text() == '—'
    fault = None
    page.locator('#link.ok').wait_for()
    assert page.locator('button:enabled').count() == 3
    assert not errors, errors
    for width in (320, 375, 430, 768):
        page.set_viewport_size({'width': width, 'height': 812})
        assert page.evaluate('document.documentElement.scrollWidth<=innerWidth')
    print('PASS mock browser page, commands:', posts, 'offline and recovery, 320/375/430/768 layout')
    browser.close()
