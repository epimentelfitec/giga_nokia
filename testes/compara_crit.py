import json, urllib.request, sys, os
sys.path.insert(0, os.environ.get('APP_PY', os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'app')))   # pasta do app Python
import bancada_fitec_gui as G
U = os.environ.get("BANCADA_URL", "http://127.0.0.1:8780")
def baixa(nome):
    return urllib.request.urlopen(U + '/dl/' + nome).read()
def compara(end, tid, jiga=None, sem_placa=False):
    csv = baixa(end['csv']); open('/tmp/t.csv', 'wb').write(csv)
    G.BT00_JIGA = jiga; G.SEM_PLACA = sem_placa
    rows = G.ler_csv('/tmp/t.csv'); t = next(x for x in G.TESTS if x['id'] == tid)
    M, C, res = G.metricas(t, rows, None)
    c2 = [list(x) for x in C]
    cm = [x for x in end['crit'] if x[0] != 'Osciloscópio']
    ok = True
    for a, b in zip(c2, cm):
        if [str(a[0]), str(a[1]), str(a[2]), a[3]] != b: ok = False; print('PY ', a); print('C  ', b)
    if len(c2) != len(cm): ok = False; print('tamanhos', len(c2), len(cm))
    print(tid, 'critérios iguais ao Python' if ok else 'DIFERENTE', '· resultado Python:', res, '· linhas CSV', len(rows))
    return M, res
if __name__ == '__main__':
    import testes.roda as roda
    j = roda.req('GET', '/api/poll?since=0&run=0&oscv=0')
    compara(j['end'], sys.argv[1] if len(sys.argv) > 1 else 'BT_00', jiga=dict(r_cal=float('nan'), r_max=0.45, data='', ok=False))
