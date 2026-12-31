from pathlib import Path
from playwright.sync_api import sync_playwright
import base64,os
root=Path(__file__).resolve().parents[1]
os.chdir(root)
with sync_playwright() as p:
    browser=p.chromium.launch(executable_path=os.environ.get('CHROMIUM','/usr/bin/chromium'),headless=True,args=['--no-sandbox','--disable-dev-shm-usage'])
    page=browser.new_page(viewport={'width':1100,'height':900})
    errors=[]
    page.on('pageerror',lambda e:errors.append(str(e)))
    page.goto((root/'web/index.html').as_uri())
    page.click('#lyrics')
    page.wait_for_timeout(150)
    data=page.locator('section canvas').evaluate('(c)=>c.toDataURL().split(",")[1]')
    (root/'previews/lyrics.png').write_bytes(base64.b64decode(data))
    assert page.locator('#lyrics').get_attribute('aria-pressed')=='true'
    page.goto((root/'console/index.html').as_uri()+'?mock=1')
    page.fill('#gate-password','demo-pass');page.fill('#gate-confirm','demo-pass');page.click('#gate-submit')
    page.locator('#workspace').wait_for(state='visible')
    page.click('[data-tab="music"]')
    page.locator('#music-file').set_input_files(str(root/'tests/lrc.fixture'))
    page.wait_for_function("document.getElementById('music-message').textContent.includes('已导入')")
    page.click('#music-start')
    page.wait_for_function("document.getElementById('music-message').textContent.includes('同步中')")
    page.click('#music-pause');page.wait_for_function("document.getElementById('music-message').textContent.includes('已暂停')")
    page.fill('#music-seek','5.5');page.click('#music-jump')
    page.wait_for_function("document.getElementById('music-message').textContent.includes('3 / 4')")
    page.click('#music-page');page.wait_for_function("document.getElementById('d-page').textContent==='歌词'")
    page.screenshot(path=str(root/'previews/console-music.png'),full_page=True)
    page.click('#music-stop');page.wait_for_function("document.getElementById('music-message').textContent.includes('同步停止')")
    page.click('[data-tab="display"]')
    page.check('#cycle');page.check('#alarm-enabled');page.fill('#alarm-time','08:15');page.click('#p-save')
    page.wait_for_timeout(100)
    assert page.is_checked('#cycle') and page.is_checked('#alarm-enabled') and page.input_value('#alarm-time')=='08:15'
    page.click('[data-tab="ai"]');page.click('#quote-gen')
    page.wait_for_function("document.getElementById('quote-result').textContent.includes('请检查')")
    page.fill('#quote-draft','早安');page.on('dialog',lambda d:d.accept())
    page.click('#quote-apply');page.wait_for_function("document.getElementById('quote-result').textContent.includes('已保存')")
    assert not errors,errors
    browser.close()
print('Real Chromium: simulator, LRC import/play/pause/seek/stop, page switch, preferences, AI quote mock OK')
