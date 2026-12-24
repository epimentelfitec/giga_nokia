# Página real no Chrome sem janela (Playwright) contra a lógica da placa compilada no PC: aba "Teste da jiga", roteiro 2
# (sem fonte) em simulação, respondendo pelos botões da página como o operador; no fim abre o relatório e o CSV.
# Código gerado com apoio de IA: revisão de par obrigatória; vincular ao Jira e versionar.
import asyncio, os
from playwright.async_api import async_playwright
U = os.environ.get('BANCADA_URL', 'http://127.0.0.1:8780') + '/'


async def main():
    async with async_playwright() as p:
        b = await p.chromium.launch(args=['--no-sandbox'])
        ctx = await b.new_context(accept_downloads=True, viewport={'width': 1700, 'height': 1050})
        pg = await ctx.new_page(); erros = []
        pg.on('pageerror', lambda e: erros.append(str(e)))
        pg.on('console', lambda m: erros.append('console ' + m.type + ': ' + m.text) if m.type == 'error' else None)
        pg.on('dialog', lambda d: asyncio.ensure_future(d.accept()))
        await pg.goto(U); await pg.wait_for_timeout(1500)
        await pg.fill('#oper', 'Eduardo'); await pg.fill('#jira', 'PROJ-123')
        await pg.check('#sim'); await pg.check('#usebox'); await pg.click('#bconn'); await pg.wait_for_timeout(1500)
        await pg.click('#vjb'); await pg.wait_for_timeout(1000)
        await pg.check('#jmsem'); await pg.wait_for_timeout(800)
        print('plano:', (await pg.inner_text('#jplt'))[:60], '·', await pg.locator('#jsteps tr').count() - 1, 'passos')
        await pg.click('#jgo'); await pg.wait_for_timeout(1500)
        n = 0; foto = False
        for _ in range(400):
            st = await pg.inner_text('#jrst')
            box = pg.locator('#jask .jask')
            if await box.count():
                if not foto: await pg.screenshot(path='/tmp/jiga_pergunta.png'); foto = True
                txt = await box.inner_text()
                await pg.fill('#jobs', 'conferido')
                bt = pg.locator('#jask button', has_text='OK')
                if not await bt.count(): bt = pg.locator('#jask button', has_text='Pular')
                await bt.first.click(); n += 1; await pg.wait_for_timeout(700)
                continue
            if 'rodando' not in st and n: break
            await pg.wait_for_timeout(300)
        await pg.wait_for_timeout(800)
        print('respostas pela página:', n, '· resultado:', (await pg.inner_text('#jres')).replace('\n', ' | ')[:200])
        await pg.screenshot(path='/tmp/jiga_fim.png', full_page=True)
        async with ctx.expect_page() as nova:
            await pg.click("button[onclick=\"jabre('doc')\"]")
        rel = await nova.value; await rel.wait_for_load_state(); await rel.wait_for_timeout(500)
        print('relatório:', rel.url.split('/')[-1], '·', (await rel.inner_text('body'))[:160].replace('\n', ' | '))
        await rel.screenshot(path='/tmp/jiga_relatorio.png', full_page=True)
        print('erros na página:', erros or 'nenhum')
        await b.close()

asyncio.run(main())
