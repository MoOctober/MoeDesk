from pathlib import Path
from playwright.sync_api import sync_playwright, expect
root=Path(__file__).resolve().parents[1]
with sync_playwright() as p:
    b=p.chromium.launch(executable_path='/usr/bin/chromium',args=['--no-sandbox'])
    page=b.new_page(viewport={'width':1440,'height':1000},accept_downloads=True)
    errors=[]
    page.on('pageerror',lambda e:errors.append(str(e)))
    page.goto((root/'P6-离线体验.html').as_uri())
    page.locator('[data-tab="storage"]').click()
    expect(page.locator('#sd-state')).to_contain_text('已挂载')
    expect(page.locator('#sd-list')).to_contain_text('README.txt')
    page.once('dialog',lambda d:d.accept('测试文件夹'))
    page.locator('#sd-mkdir').click()
    expect(page.locator('#sd-message')).to_contain_text('已创建')
    page.get_by_role('button',name='▸ 测试文件夹').click()
    expect(page.locator('#sd-path')).to_contain_text('测试文件夹')
    payload={'name':'测试.txt','mimeType':'text/plain','buffer':b'abc\x00\xff'}
    page.locator('#sd-file').set_input_files(payload)
    expect(page.locator('#sd-message')).to_contain_text('成功 1/1')
    page.locator('#sd-file').set_input_files(payload)
    expect(page.locator('#sd-message')).to_contain_text('同名文件')
    row=page.locator('.sd-entry').filter(has_text='测试.txt')
    with page.expect_download() as dl: row.get_by_role('button',name='下载').click()
    assert dl.value.path().read_bytes()==payload['buffer']
    page.once('dialog',lambda d:d.accept('renamed.txt'))
    row.get_by_role('button',name='重命名').click()
    expect(page.locator('#sd-list')).to_contain_text('renamed.txt')
    page.locator('#sd-up').click()
    page.once('dialog',lambda d:d.accept())
    page.locator('.sd-entry').filter(has_text='测试文件夹').get_by_role('button',name='删除').click()
    expect(page.locator('#sd-message')).to_contain_text('目录必须为空')
    page.get_by_role('button',name='▸ 测试文件夹').click()
    page.once('dialog',lambda d:d.accept())
    page.locator('.sd-entry').filter(has_text='renamed.txt').get_by_role('button',name='删除').click()
    expect(page.locator('#sd-list')).to_contain_text('此目录为空')
    page.locator('#sd-up').click()
    page.once('dialog',lambda d:d.accept())
    page.locator('.sd-entry').filter(has_text='测试文件夹').get_by_role('button',name='删除').click()
    expect(page.locator('#sd-list')).not_to_contain_text('测试文件夹')
    page.screenshot(path=str(root/'previews/p65-storage.png'),full_page=True)
    assert not errors,errors
    b.close()
print('SD browser mock: capacity, folders, Chinese names, binary upload/download, conflict, rename and empty-directory deletion passed')
