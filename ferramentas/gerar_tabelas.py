"""Gera os arquivos src/gerado/*.h do firmware da Bancada FITec no STM32 a partir do app Python (mesma pasta do app).

Uso (no PC, com o app Python R13.x ao lado):
    python ferramentas/gerar_tabelas.py <pasta_do_app_python> <pasta_do_projeto_stm32>

O que sai:
  - pagina.h ....... a página do app (bancada_fitec_web.PAGE) compactada em gzip, com um ajuste no fim para o STM32
                     (hora do PC, forma de onda calculada na placa, pontos do gráfico e arquivos pelo navegador)
  - catalogo.h ..... os ensaios (TESTS): identificação, modo, limites, caixa, passos com os parâmetros padrão,
                     o texto de preparação (test_info sem a forma de onda) com/sem caixa e com/sem placa, os textos do
                     relatório e das pausas da sequência, MK, KIND e critérios (CRIT)
Rodar de novo sempre que o app Python mudar (ensaios, textos, critérios ou página).
Código gerado com apoio de IA: revisão de par obrigatória; vincular ao Jira e versionar.
"""
import gzip, json, os, sys

app, proj = sys.argv[1], sys.argv[2]
sys.path.insert(0, app)
import bancada_fitec_gui as G          # noqa: E402
import bancada_fitec_web as W          # noqa: E402

VER_FW = 'FW2.0 etapa 1'
OUT = os.path.join(proj, 'src', 'gerado')
os.makedirs(OUT, exist_ok=True)

# textos do app do PC que mudam na placa (arquivos saem pelo navegador)
SUBST = [('4. No fim: CSV e relatório Word ficam em Documentos\\Bancada_FITec (botão "Abrir relatório").',
          '4. No fim: CSV e relatório ficam na memória da placa e o navegador baixa os dois (botões "Relatório" e "CSV"; 📁 Pasta lista os arquivos).')]


def subst(x):
    if isinstance(x, str):
        for a, b in SUBST: x = x.replace(a, b)
        return x
    if isinstance(x, list): return [subst(y) for y in x]
    if isinstance(x, tuple): return tuple(subst(y) for y in x)
    if isinstance(x, dict): return {k: subst(v) for k, v in x.items()}
    return x


def cstr(s):
    """Literal C (UTF-8), quebrado em pedaços para não passar de ~500 caracteres por linha."""
    b = str(s if s is not None else '').encode('utf-8')
    out, cur = [], ''
    for ch in b:
        c = chr(ch)
        if c == '\\': e = '\\\\'
        elif c == '"': e = '\\"'
        elif c == '\n': e = '\\n'
        elif c == '\r': e = '\\r'
        elif c == '\t': e = '\\t'
        elif ch < 32 or ch >= 128: e = '\\%03o' % ch
        elif c == '?': e = '\\?'            # evita trígrafos
        else: e = c
        cur += e
        if len(cur) > 480: out.append('"' + cur + '"'); cur = ''
    out.append('"' + cur + '"')
    return '\n    '.join(out)


def carray(name, data):
    lin = []
    for i in range(0, len(data), 24):
        lin.append(', '.join(str(x) for x in data[i:i + 24]))
    return f'static const uint8_t {name}[{len(data)}] = {{\n  ' + ',\n  '.join(lin) + '\n};\n'


def jdump(x):
    return json.dumps(W.clean(x), ensure_ascii=False, separators=(',', ':'))


# ----------------------------------------------------------------------------------------------------------- página
AJUSTE = r'''<script>
/* ===== STM32 (Bancada FITec na NUCLEO-H563ZI) – ajustes da página do app Python ===== */
(function(){
 const F0=window.fetch.bind(window);                       // hora do PC em cada pedido (a placa não tem relógio acertado)
 window.fetch=function(u,o){o=Object.assign({},o||{});const h=new Headers(o.headers||{});h.set('X-Hora',String(Date.now()));h.set('X-Fuso',String(-new Date().getTimezoneOffset()));o.headers=h;return F0(u,o)};
 let NX=0,NXRUN=-1;const VIU={},BAIX={};let SEQV=false;
 function baixarOn(){try{return localStorage.getItem('baixar_auto')!=='0'}catch(e){return true}}
 function baixa(nome){if(!nome)return;const n=String(nome).split(/[\\/]/).pop();const a=document.createElement('a');a.href='/dl/'+encodeURIComponent(n);a.download=n;document.body.appendChild(a);a.click();a.remove()}
 function fim(j){if(j.running)VIU[j.run]=1;const e=j.end;
  if(e&&VIU[j.run]&&!BAIX[j.run]){BAIX[j.run]=1;if(baixarOn()){baixa(e.csv);setTimeout(()=>baixa(e.doc),700)}}
  const q=j.seq;if(q&&['rodando','pausa'].includes(q.state))SEQV=true;
  if(q&&SEQV&&q.doc&&!['rodando','pausa'].includes(q.state)){SEQV=false;if(baixarOn())setTimeout(()=>baixa(q.doc),1500)}}
 const G0=get;
 get=async function(u){
  if(u.startsWith('/api/test?')){const r=await Promise.all([G0(u),G0('/api/wave?'+u.slice(10))]);return Object.assign(r[0],r[1])}
  if(u.startsWith('/api/poll?')){const q=new URLSearchParams(u.slice(10));if(+q.get('run')===NXRUN)q.set('since',NX);
   const j=await G0('/api/poll?'+q.toString());NX=j.nx;NXRUN=j.run;try{fim(j)}catch(e){}return j}
  return G0(u)};
 const P0=post;                                             // arquivos: abrir/baixar pelo navegador
 post=async function(u,b){
  if(u==='/api/open'){const n=String((b&&b.path)||'').split(/[\\/]/).pop();if(n)window.open('/dl/'+encodeURIComponent(n),'_blank');return {ok:true}}
  if(u==='/api/folder'){window.open('/dl/','_blank');return {ok:true}}
  return P0(u,b)};
 try{const bt=[...document.querySelectorAll('button')].find(x=>(x.getAttribute('onclick')||'').includes('/api/folder'));
  if(bt){bt.insertAdjacentHTML('afterend','<label class="small" style="margin-left:8px" title="O navegador baixa o CSV e o relatório no fim de cada ensaio (os arquivos ficam na memória da placa só até o próximo ensaio)"><input type="checkbox" id="baixauto"> baixar no fim</label>');
   const c=document.getElementById('baixauto');c.checked=baixarOn();c.onchange=()=>{try{localStorage.setItem('baixar_auto',c.checked?'1':'0')}catch(e){}}}}catch(e){}
})();
</script>
'''
page = W.PAGE
i = page.rfind('</body>')
page = page[:i] + AJUSTE + page[i:] if i >= 0 else page + AJUSTE
pg = gzip.compress(page.encode('utf-8'), 9)
with open(os.path.join(OUT, 'pagina.h'), 'w', encoding='utf-8') as f:
    f.write('// GERADO por ferramentas/gerar_tabelas.py – não editar à mão (incluir só em api.cpp)\n#pragma once\n#include <stdint.h>\n')
    f.write(f'// página do app {W.VER} ({len(page.encode())} bytes, gzip {len(pg)} bytes)\n')
    f.write(carray('PAGINA_GZ', pg))


# ----------------------------------------------------------------------------------------------------------- catálogo
class _Box:            # caixa "presente" para o texto de preparação sair com a montagem pela jiga
    idn = 'FITEC,CAIXA_AUTO,CX-001,FW2.0/H563ZI'; alive = True; stat = {}
class _BenchCx:
    box = _Box(); sim = False; osc = None; mode = 'PAR'
class _BenchSem:
    box = None; sim = False; osc = None; mode = 'PAR'

notas, nidx = [], {}
def nota_i(n):
    n = str(n or '')
    if n not in nidx: nidx[n] = len(notas); notas.append(n)
    return nidx[n]
# notas dos passos gerados na placa quando o operador muda os parâmetros (BT_05/06/10/15)
for n_ in ['desce', 'sobe', 'início', 'teste funcional', 'sobretensão', 'com entrada', 'sem entrada', 'volta'] + [f'queda {5*k} %' for k in range(1, 21)]:
    nota_i(n_)

FLAGS = ['skip', 'direct', 'jiga', 'so_sem_caixa', 'inv', 'auto', 'swcut', 'ch3', 'needs']
H = ['// GERADO por ferramentas/gerar_tabelas.py – não editar à mão', '#pragma once', '#include <stdint.h>', '#include <math.h>',
     f'#define CAT_VER "{VER_FW} · catálogo de {W.VER} / {G.APP_VER}"', '']
H.append('enum { ' + ', '.join(f'BX_{k.upper()} = {1 << i}' for i, k in enumerate(FLAGS)) + ' };')
H.append('struct Passo { double v; double dur; uint8_t nota; };      // v = NAN: entrada aberta (None no Python)')
H.append('struct Ensaio { const char* id; const char* mk; const char* nome; const char* kind; const char* mode; float ovp, ocp; bool cp;')
H.append('  const char* img; const char* mont; uint8_t rel; uint16_t flags; float vreg; const Passo* passos; uint16_t npassos;')
H.append('  const uint8_t* info_gz[4]; uint16_t info_len[4];   // test_info sem wave/potf: [caixa*2 + sem_placa]')
H.append('  const char* params_json; const char* prep_rel; const char* ylabel; const char* instr_onde; };   // prep_rel: seções 1–3 (relatório)')
H.append('struct Crit { const char* nome; float a; float b; };')
H.append('struct Mont { const char* img; const char* txt[2][2]; const char* osc[2]; };   // [caixa][sem_placa]')
H.append('extern const Ensaio ENSAIOS[]; extern const int N_ENSAIOS;')
H.append('extern const char* const NOTAS[]; extern const int N_NOTAS;')
H.append('extern const char INIT_FIXO[];')
H.append('extern const Crit CRITS[]; extern const int N_CRITS;')
H.append('extern const Mont MONTS[]; extern const int N_MONTS;')
H.append('extern const char* const TCN[4];')
H.append('extern const float POT_MAX, FONTE_FRAC, CARGA_IMAX, CARGA_IMAX_B, POT_MAX_B;')
H.append('extern const char APP_NOME[]; extern const char APP_PY_VER[];')
H.append('extern const char CRIT_ROTULO[]; extern const char CRIT_TXT_VSYS[]; extern const char CRIT_TXT_EFF[]; extern const char CRIT_TXT_TODOS[];')
H.append('#ifdef CATALOGO_DADOS')
L = []
blobs, ens, gz_uni = [], [], {}
def gz_blob(txt):
    if txt in gz_uni: return gz_uni[txt]
    g = gzip.compress(txt.encode('utf-8'), 9); nm = f'IG{len(gz_uni)}'
    blobs.append(carray(nm, g)); gz_uni[txt] = (nm, len(g)); return gz_uni[txt]

for k, t in enumerate(G.TESTS):
    try: st = t['steps'](t['params'])
    except Exception as e: st = []; print('AVISO passos', t['id'], e)
    ps = []
    for v, d, n in st:
        vv = 'NAN' if v is None else repr(float(v))
        ps.append(f'{{{vv}, {float(d)!r}, {nota_i(n)}}}')
    nm = f'P{k}'
    if ps: blobs.append(f'static const Passo {nm}[] = {{' + ', '.join(ps) + '};')
    infos = []
    for cx in (False, True):
        W.S['bench'] = _BenchCx() if cx else _BenchSem()
        for sp in (False, True):
            info = W.test_info(t['id'], {}, sp); info.pop('wave', None); info.pop('potf', None)
            infos.append(gz_blob(jdump(subst(info))))
    bx = t.get('box', {})
    fl = ' | '.join(f'BX_{f_.upper()}' for f_ in FLAGS if bx.get(f_)) or '0'
    vreg = float(bx.get('vreg') or 0)
    prep_rel = jdump(subst(G.prep_steps(t)[:3]))
    onde = t['instr'][1] if t['kind'] == 'ext' and len(t.get('instr') or []) > 1 else ''
    ens.append('  {' + ', '.join([cstr(t['id']), cstr(t['mk']), cstr(t['nome']), cstr(t['kind']), cstr(t['mode']),
                                  f'{float(t["ovp"] or 0)!r}f', f'{float(t["ocp"] or 0)!r}f', 'true' if t['cp'] else 'false',
                                  cstr(t['img']), cstr(t.get('mont') or ''), str(int(bx.get('rel', 0))), fl, f'{vreg!r}f',
                                  nm if ps else 'nullptr', str(len(ps)),
                                  '{' + ', '.join(x[0] for x in infos) + '}', '{' + ', '.join(str(x[1]) for x in infos) + '}',
                                  cstr(jdump(t['params'])), cstr(prep_rel), cstr(t.get('ylabel') or 'VIN (V)'), cstr(onde)]) + '}')
W.S['bench'] = None
L += blobs
L.append(f'const char* const NOTAS[{len(notas)}] = {{' + ', '.join(cstr(n) for n in notas) + '};')
L.append(f'const int N_NOTAS = {len(notas)};')
L.append(f'const Ensaio ENSAIOS[{len(ens)}] = {{\n' + ',\n'.join(ens) + '\n};')
L.append(f'const int N_ENSAIOS = {len(ens)};')
# /api/init: parte fixa (mk, kind, tests, app); o firmware completa ver, cal, dp, dl, osc, logdir, cfg
fixo = dict(app=G.APP, mk=G.MK, kind=G.KIND, tests=[dict(id=t['id'], mk=t['mk'], nome=t['nome'], kind=t['kind']) for t in G.TESTS])
L.append('const char INIT_FIXO[] = ' + cstr(jdump(fixo)[1:-1]) + ';      // sem as chaves de fora')
cr = []
for k_, v in G.CRIT.items():
    if isinstance(v, (int, float)) and not isinstance(v, bool): cr.append(f'{{{cstr(k_)}, {float(v)!r}f, NAN}}')
    elif isinstance(v, (list, tuple)) and len(v) == 2 and all(isinstance(x, (int, float)) for x in v):
        cr.append(f'{{{cstr(k_)}, {float(v[0])!r}f, {float(v[1])!r}f}}')
L.append(f'const Crit CRITS[{len(cr)}] = {{' + ', '.join(cr) + '};')
L.append(f'const int N_CRITS = {len(cr)};')
imgs = sorted({t['img'] or 'con_geral' for t in G.TESTS} | set(G.MONT))
ms = []
for im in imgs:
    tx = [[G.mont_txt(im, c, s) for s in (False, True)] for c in (False, True)]
    ms.append('  {' + cstr(im) + ', {{' + cstr(tx[0][0]) + ', ' + cstr(tx[0][1]) + '}, {' + cstr(tx[1][0]) + ', ' + cstr(tx[1][1]) + '}}, {' +
              cstr(G.osc_pos(im, False)) + ', ' + cstr(G.osc_pos(im, True)) + '}}')
L.append(f'const Mont MONTS[{len(ms)}] = {{\n' + ',\n'.join(ms) + '\n};')
L.append(f'const int N_MONTS = {len(ms)};')
L.append('const char* const TCN[4] = {' + ', '.join(cstr(x) for x in G.TCN) + '};')
L.append(f'const float POT_MAX = {float(G.POT_MAX)!r}f, FONTE_FRAC = {float(G.FONTE_FRAC)!r}f, CARGA_IMAX = {float(G.CARGA_IMAX)!r}f, '
         f'CARGA_IMAX_B = {float(G.CARGA_IMAX)!r}f, POT_MAX_B = {float(G.POT_MAX)!r}f;')
L.append(f'const char APP_NOME[] = {cstr(G.APP)};')
L.append(f'const char APP_PY_VER[] = {cstr(G.APP_VER + " / " + W.VER)};')
L.append(f'const char CRIT_ROTULO[] = {cstr(G.crit_rotulo())};')
L.append(f'const char CRIT_TXT_VSYS[] = {cstr(G.CRIT_TXT["vsys"])};')
L.append(f'const char CRIT_TXT_EFF[] = {cstr(G.CRIT_TXT["eff"])};')
L.append(f'const char CRIT_TXT_TODOS[] = {cstr("; ".join(G.CRIT_TXT.values()))};')
L.append('#endif')
with open(os.path.join(OUT, 'catalogo.h'), 'w', encoding='utf-8') as f:
    f.write('\n'.join(H + L) + '\n')
print(f'página: {len(pg)} bytes gzip · ensaios: {len(ens)} · textos únicos: {len(gz_uni)} ({sum(x[1] for x in gz_uni.values())} bytes gzip) · '
      f'notas: {len(notas)} · critérios: {len(cr)} · montagens: {len(ms)}')
