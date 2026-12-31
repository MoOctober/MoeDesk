"""Optional real browser acceptance suite; run with Chromium installed."""
from pathlib import Path
import os
from playwright.sync_api import sync_playwright
root=Path(__file__).resolve().parents[1]
with sync_playwright() as p:
 b=p.chromium.launch(executable_path=os.environ.get('CHROMIUM','/usr/bin/chromium'),args=['--no-sandbox'])
 page=b.new_page(viewport={'width':1440,'height':1000});errors=[]
 page.on('pageerror',lambda e:errors.append(str(e)))
 page.set_content((root/'P6-离线体验.html').read_text())
 page.locator('#screen-save').wait_for();page.wait_for_function("!document.getElementById('screen-save').disabled")
 assert page.locator('#preview-state').inner_text()=='模拟画面'
 page.screenshot(path=str(root/'previews/p6-console.png'),full_page=True)
 for i in range(3):
  page.locator(f'[data-layout="{i}"]').click()
  page.wait_for_function("document.getElementById('d-page').textContent.endsWith('"+'ABC'[i]+"')")
 for name in ['clock','lyrics','home']:page.locator(f'[data-page="{name}"]').click()
 for name in ['character','ai','display','music','device','dashboard']:
  page.locator(f'[data-tab="{name}"]').click()
  assert page.locator(f'#tab-{name}').is_visible()
 page.set_viewport_size({'width':390,'height':844})
 assert page.evaluate('document.documentElement.scrollWidth<=innerWidth')
 page.screenshot(path=str(root/'previews/p6-mobile.png'),full_page=True)
 assert not errors,errors
 b.close()
print('P6 Chromium desktop/mobile navigation and preview OK')
