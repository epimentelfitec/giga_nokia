#!/usr/bin/env python3
# Roteiros guiados da jiga (aba "Teste da jiga") na placa × no app Python R13.29, em simulação, com as mesmas respostas
# do operador: compara o plano de cada roteiro, as perguntas feitas, o resultado de cada passo, a mensagem final, as pontes,
# a calibração e o CSV do roteiro. As únicas diferenças aceitas são os textos "O que é feito" que citavam o Arduino
# (passos de comunicação, relés um a um, intertravamentos, watchdog e IGN_OUT), reescritos para a NUCLEO.
# Uso: placa no PC (PORTA=8780 ./bancada_pc) + app Python (python3 -c "import bancada_fitec_web as W; W.main(False, 8765)")
#      BANCADA_URL=http://127.0.0.1:8780 PY_URL=http://127.0.0.1:8765 python3 testes/teste_jiga.py
# Código gerado com apoio de IA: revisão de par obrigatória; vincular ao Jira e versionar.
import json, os, re, sys, threading, time, urllib.request, csv, io

URL = {'placa': os.environ.get('BANCADA_URL', 'http://127.0.0.1:8780'), 'python': os.environ.get('PY_URL', 'http://127.0.0.1:8765')}
H = {'X-Bancada': '1', 'Content-Type': 'application/json', 'X-Fuso': '-180'}
NUCLEO = ('Caixa responde', '– canal', 'juntos é recusado', 'watchdog', 'IGN_OUT pelo -TF1')   # passos com o texto "O que é feito" adaptado


def req(lado, m, u, body=None):
    h = dict(H, **{'X-Hora': str(int(time.time() * 1000))})
    r = urllib.request.Request(URL[lado] + u, data=json.dumps(body).encode() if body is not None else None, headers=h, method=m)
    try:
        with urllib.request.urlopen(r, timeout=30) as f: d = f.read()
        return json.loads(d) if d[:1] in (b'{', b'[') else d
    except urllib.error.HTTPError as e: return {'HTTP': e.code, **json.load(e)}


def politica(cen):
    """Respostas do operador (iguais nos dois lados): devolve f(cur, nome, ask, tentativa) → (resposta, obs)."""
    def f(cur, nome, ask, k):
        t, bot = ask['texto'], ask['botoes']
        if 'manter' in bot: return (cen.get('tira', 'manter'), '')
        if 'cancelar' in bot: return ('cancelar' if cen.get('cancela') == cur else 'ok', '')
        if bot == ['falha', 'pular']: return ('pular', '')
        if 'Faixa aceita' in t:
            if cen.get('faltou') == cur and k == 0: return ('ok', 'sem número')
            if 'pack' in t: return ('pular', '')
            ex = re.search(r'\(ex\.: ([^)]*)\)', t)
            x = ex.group(1) if ex else '1'
            if cen.get('fora') == cur: x = '99,9'
            if cen.get('menos') == cur: x = '−' + x.lstrip('-−')
            return ('ok', f'li {x} V no multímetro')
        if cen.get('falha') == cur: return ('falha', 'não clicou')
        if cen.get('pula') == cur: return ('pular', '')
        return ('ok', cen.get('obs', ''))
    return f


def roda(lado, cen, out):
    p = dict(modo=cen['modo'], v=cen.get('v', '12'), ign=cen.get('ign', True), cal=cen.get('cal', 'auto'), rmax=cen.get('rmax', '0.45'),
             operador='Eduardo', jira='PROJ-9', logdir='')
    if lado == 'python': p.pop('logdir')
    r = req(lado, 'POST', '/api/jiga/start', p)
    if 'erro' in r: out['erro'] = r['erro']; return
    pol = politica(cen); perg = []; visto = {}; t0 = time.time()
    while time.time() - t0 < 400:
        j = req(lado, 'GET', '/api/jiga'); R = j['rot']
        if R['ask']:
            cur = R['cur']; key = (cur, R['ask']['texto'])
            if key not in visto:
                k = sum(1 for c, _ in visto if c == cur); visto[key] = 1
                resp, obs = pol(cur, R['steps'][cur]['nome'], R['ask'], k)
                perg.append((cur, R['ask']['texto'], R['ask']['botoes'], resp))
                if cen.get('para') == cur: req(lado, 'POST', '/api/jiga/stop', {})
                else: req(lado, 'POST', '/api/jiga/resp', dict(r=resp, obs=obs))
        if R['state'] != 'rodando' and not R['ask']: break
        time.sleep(0.15)
    out.update(fim=j, perg=perg)
    nome = (R.get('csv') or '').replace('\\', '/').split('/')[-1]
    if lado == 'placa' and nome: out['csv'] = req(lado, 'GET', '/dl/' + nome).decode('utf-8-sig')
    elif R.get('csv'): out['csv'] = open(R['csv'], encoding='utf-8-sig').read()
    if lado == 'placa' and R.get('doc'):
        h = req(lado, 'GET', '/dl/' + R['doc']); out['html'] = h.decode() if isinstance(h, bytes) else str(h)


def compara(nome, a, b, ok, adapt_expl=False):
    if a == b: return ok
    print(f'  ≠ {nome}:\n    placa : {str(a)[:600]}\n    python: {str(b)[:600]}'); return False


def passos_iguais(sa, sb, com_med=True):
    ok = len(sa) == len(sb)
    if not ok: print(f'  ≠ nº de passos placa {len(sa)} python {len(sb)}')
    for i, (x, y) in enumerate(zip(sa, sb)):
        for k in ('grupo', 'nome', 'tipo', 'esp') + (('med', 'res') if com_med else ()):
            ok = compara(f'passo {i + 1} {k}', x.get(k), y.get(k), ok)
        if not any(s in x['nome'] for s in NUCLEO): ok = compara(f'passo {i + 1} expl', x.get('expl'), y.get('expl'), ok)
    return ok


def main():
    tudo = True
    for lado in URL:
        print(lado, req(lado, 'POST', '/api/connect', dict(sim=True, usebox=True, com='', dp='10.0.0.5', dl='10.0.0.6', useosc=False)).get('conn', '?')[:80])
        req(lado, 'POST', '/api/jiga/painel', dict(acao='adapt', on=False))
    # 1) planos (sem rodar)
    for pl in [dict(modo='rele'), dict(modo='sem'), dict(modo='com', v='12', ign=True, cal='auto', rmax='0.45'), dict(modo='com', v='9,5', ign=False, cal='nao', rmax='0,30'),
               dict(modo='com', v='abc', ign=True, cal='auto', rmax='x'), dict(modo='com', v=30, ign=1, cal='auto', rmax=5), dict(modo='xyz', v='4'), dict()]:
        a, b = req('placa', 'POST', '/api/jiga/plano', pl), req('python', 'POST', '/api/jiga/plano', pl)
        ok = compara('modo', a.get('modo'), b.get('modo'), True) and passos_iguais(a['steps'], b['steps'], False)
        print(f'plano {pl}: {"OK" if ok else "DIFERENTE"} ({len(a["steps"])} passos)'); tudo &= ok
    # 2) roteiros completos, em paralelo nos dois lados
    cens = [dict(nome='1 só relés', modo='rele', falha=4, obs='ok visto'),
            dict(nome='2 sem fonte', modo='sem', pula=5),
            dict(nome='3 com fonte, ign, calibração', modo='com', v='12', faltou=4, menos=5),
            dict(nome='3 de novo (variação da calibração), tirar as pontes', modo='com', v='12', tira='ok', fora=6),
            dict(nome='3 sem ign, sem calibração, 9,5 V', modo='com', v='9,5', ign=False, cal='nao', rmax='0,30', tira='pular'),
            dict(nome='3 cancelado na preparação', modo='com', cancela=0),
            dict(nome='2 parado (Parar) no 3º relé', modo='sem', para=4)]
    for cen in cens:
        res = {'placa': {}, 'python': {}}
        th = [threading.Thread(target=roda, args=(l, cen, res[l])) for l in URL]
        for t in th: t.start()
        for t in th: t.join()
        a, b = res['placa'], res['python']
        if 'erro' in a or 'erro' in b:
            ok = compara('erro', a.get('erro'), b.get('erro'), True); print(f'roteiro {cen["nome"]}: {"OK" if ok else "DIFERENTE"} (erro)'); tudo &= ok; continue
        ok = compara('perguntas', a['perg'], b['perg'], True)
        Ra, Rb = a['fim']['rot'], b['fim']['rot']
        for k in ('state', 'modo', 'res', 'msg'): ok = compara(k, Ra[k], Rb[k], ok)
        ok = passos_iguais(Ra['steps'], Rb['steps']) and ok
        ok = compara('pontes', a['fim']['adapt'], b['fim']['adapt'], ok)
        ca, cb = dict(a['fim']['cal']), dict(b['fim']['cal']); ca.pop('data', None); cb.pop('data', None)
        for k in ('r_in', 'r_out', 'r_tot', 'r_caixa', 'r_xd6'):
            for c in (ca, cb):
                if c.get(k) is not None: c[k] = round(c[k], 5)
        ok = compara('calibração', ca, cb, ok)
        if 'csv' in a and 'csv' in b:
            la = list(csv.reader(io.StringIO(a['csv']), delimiter=';')); lb = list(csv.reader(io.StringIO(b['csv']), delimiter=';'))
            for x, y in zip(la, lb):
                if any(s in x[2] for s in NUCLEO): x[3] = y[3] = ''
            ok = compara('CSV', la, lb, ok)
        else: ok = compara('CSV existe', 'csv' in a, 'csv' in b, ok)
        if 'html' in a: ok = compara('relatório HTML', Ra['res'] in a['html'] and 'TESTE DA MONTAGEM DA JIGA' in a['html'], True, ok)
        print(f'roteiro {cen["nome"]}: {"OK" if ok else "DIFERENTE"} · {Ra["res"]} · {len(a["perg"])} perguntas · {Ra["msg"][:90]}'); tudo &= ok
    print('TUDO IGUAL' if tudo else 'HÁ DIFERENÇAS'); return 0 if tudo else 1


if __name__ == '__main__': sys.exit(main())
