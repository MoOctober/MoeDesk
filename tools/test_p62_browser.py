"""Executable offline acceptance + resource download checks in Chromium."""
from pathlib import Path
import os, tempfile
from playwright.sync_api import sync_playwright, expect
root=Path(__file__).resolve().parents[1]
with sync_playwright() as p:
    b=p.chromium.launch(executable_path=os.environ.get('CHROMIUM','/usr/bin/chromium'),args=['--no-sandbox'])
    page=b.new_page(viewport={'width':1440,'height':1000},accept_downloads=True)
    errors=[]
    page.on('pageerror',lambda e:errors.append(str(e)))
    page.on('dialog',lambda d:d.accept())
    page.goto((root/'P6-离线体验.html').as_uri())
    expect(page.locator('#preview-state')).to_have_text('模拟画面')
    expect(page.locator('#screen-save')).to_be_enabled()
    snap=lambda: page.locator('#screen').evaluate('(c)=>c.toDataURL()')
    # Freeze comparisons within the same minute; verify candidate does not change applied status.
    first=snap()
    page.locator('[data-layout="1"]').click()
    expect(page.locator('#d-page')).to_have_text('首页 · A')
    assert snap()==first
    page.locator('#layout-cancel').click()
    expect(page.locator('#layout-apply')).to_be_disabled()
    page.locator('[data-layout="1"]').click()
    page.screenshot(path=str(root/'previews/p62-console.png'),full_page=True)
    page.locator('#layout-apply').click()
    expect(page.locator('#d-page')).to_have_text('首页 · B')
    page.wait_for_function("(before)=>document.getElementById('screen').toDataURL()!==before",arg=first)
    second=snap()
    page.locator('[data-page="clock"]').click()
    expect(page.locator('#d-page')).to_have_text('首页 · B')
    expect(page.locator('#preview-state')).to_contain_text('候选 · 时钟')
    assert snap()!=second
    page.locator('#page-cancel').click()
    expect(page.locator('#preview-state')).to_have_text('模拟画面')
    assert snap()==second
    page.locator('[data-page="clock"]').click()
    page.locator('#page-apply').click()
    expect(page.locator('#d-page')).to_have_text('时钟')
    page.locator('[data-tab="daily"]').click()
    expect(page.locator('#daily-time')).to_have_value('08:00')
    expect(page.locator('#daily-enabled')).to_be_checked()
    expect(page.locator('#daily-preference')).to_have_value('日系、治愈、奇幻、轻小说、ACG音乐')
    page.locator('#daily-time').fill('09:15')
    page.locator('#daily-save').click()
    expect(page.locator('#daily-message')).to_contain_text('设置已保存')
    page.locator('#daily-refresh').click()
    expect(page.locator('.daily-result')).to_have_count(3)
    page.screenshot(path=str(root/'previews/p62-ai.png'),full_page=True)
    page.locator('#daily-page').click()
    page.locator('[data-tab="dashboard"]').click()
    expect(page.locator('#d-page')).to_have_text('每日推荐')
    page.wait_for_timeout(250)
    page.locator('#screen').screenshot(path=str(root/'previews/p62-daily.png'))
    page.locator('[data-tab="music"]').click()
    page.screenshot(path=str(root/'previews/p62-music.png'),full_page=True)
    for id in ['music-windows-download','music-android-download','music-guide-download','music-demo-download']:
        with page.expect_download() as info:page.locator('#'+id).click()
        download=info.value
        assert Path(download.path()).read_bytes()==(root/'music_resources'/download.suggested_filename).read_bytes()
    for name in ['character','display','device','dashboard']:
        page.locator(f'[data-tab="{name}"]').click()
        expect(page.locator(f'#tab-{name}')).to_be_visible()
    page.set_viewport_size({'width':390,'height':844})
    assert page.evaluate('document.documentElement.scrollWidth<=innerWidth')
    page.screenshot(path=str(root/'previews/p62-mobile.png'),full_page=True)
    assert not errors,errors
    b.close()
print('P6.2 Chromium: apply/cancel, preview, daily config and 3 results, 4 actual downloads, mobile layout, no JS errors OK')
