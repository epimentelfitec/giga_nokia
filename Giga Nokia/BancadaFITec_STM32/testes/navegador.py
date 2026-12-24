# Teste da página real (a mesma do app Python + ajuste do STM32) contra a lógica da placa compilada no PC (simulação)
import asyncio, json, os
from playwright.async_api import async_playwright
U = 'http://127.0.0.1:8780/'
async def main():
    async with async_playwright() as p:
        b = await p.chromium.launch(args=['--no-sandbox'])
        ctx = await b.new_context(accept_downloads=True, viewport={'width': 1500, 'height': 1000})
        pg = await ctx.new_page()
        erros = []
        pg.on('pageerror', lambda e: erros.append(str(e)))
        pg.on('console', lambda m: erros.append('console ' + m.type + ': ' + m.text) if m.type == 'error' else None)
        pg.on('dialog', lambda d: asyncio.ensure_future(d.accept()))
        baixados = []
        pg.on('download', lambda d: baixados.append(d.suggested_filename))
        await pg.goto(U); await pg.wait_for_timeout(1500)
        print('título:', await pg.title(), '· subtítulo:', await pg.inner_text('#sub'))
        await pg.check('#sim'); await pg.check('#usebox')
        await pg.click('#bconn'); await pg.wait_for_timeout(1500)
        print('estado:', await pg.inner_text('#st'))
        await pg.click('#vjb'); await pg.wait_for_timeout(1200)
        await pg.check('#jadp'); await pg.wait_for_timeout(800)
        print('jiga msg:', await pg.inner_text('#jmsg'))
        await pg.screenshot(path='/tmp/jiga.png', full_page=False)
        await pg.click('#vjb'); await pg.wait_for_timeout(800)
        await pg.click('#c-BT_00'); await pg.wait_for_timeout(1200)
        print('ensaio:', await pg.inner_text('#hid'), '·', await pg.inner_text('#hnm'))
        await pg.fill('#jira', 'PROJ-123'); await pg.fill('#oper', 'Eduardo')
        await pg.click('#go'); await pg.wait_for_timeout(15000)
        await pg.screenshot(path='/tmp/rodando.png', full_page=False)
        for _ in range(60):
            r = await pg.inner_text('#res')
            if 'APROVADO' in r or 'REPROVADO' in r or 'ERRO' in r: break
            await pg.wait_for_timeout(1000)
        await pg.wait_for_timeout(3000)
        print('resultado:', (await pg.inner_text('#res'))[:300].replace('\n', ' | '))
        print('downloads automáticos:', baixados)
        await pg.screenshot(path='/tmp/fim.png', full_page=False)
        # relatório
        rel = await ctx.new_page(); await rel.goto(U + 'dl/'); print('lista /dl/:', (await rel.inner_text('body'))[:400].replace('\n', ' | '))
        nome = [x for x in baixados if x.endswith('.html')]
        if nome:
            await rel.goto(U + 'dl/' + nome[0]); await rel.wait_for_timeout(500)
            await rel.screenshot(path='/tmp/relatorio.png', full_page=True)
            await rel.pdf(path='/tmp/relatorio.pdf', format='A4') if False else None
            print('relatório h1:', await rel.inner_text('h1'), '· banner:', await rel.inner_text('.ban'))
        print('erros da página:', erros[:10])
        await b.close()
asyncio.run(main())
