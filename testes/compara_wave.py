import json, gzip, urllib.request, urllib.parse, sys, os
sys.path.insert(0, os.environ.get('APP_PY', os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'app')))   # pasta do app Python
import bancada_fitec_web as W, bancada_fitec_gui as G
U = os.environ.get("BANCADA_URL", "http://127.0.0.1:8780")
def get(u, gz=False):
    r = urllib.request.Request(U + u, headers={'X-Bancada': '1', 'Accept-Encoding': 'gzip'})
    b = urllib.request.urlopen(r).read()
    return json.loads(gzip.decompress(b) if gz else b)
W.S['bench'] = None
def cmp(x, y):
    if isinstance(x, (int, float)) and isinstance(y, (int, float)): return abs(x - y) <= 1e-4 * max(1, abs(x))
    if isinstance(x, list) and isinstance(y, list): return len(x) == len(y) and all(cmp(i, j) for i, j in zip(x, y))
    if isinstance(x, dict) and isinstance(y, dict): return x.keys() == y.keys() and all(cmp(x[i], y[i]) for i in x)
    return x == y
bad = n = 0
for t in G.TESTS:
    ps = [{}]
    if 'ua' in t['params']: ps += [{'ua': 12.0}, {'ua': '13,5'}]
    if 'usmin' in t['params']: ps += [{'usmin': 10.0}]
    if 'v' in t['params']: ps += [{'v': 17.0, 'min': 2}]
    if t['id'] == 'BT_15': ps += [{'min': 1}]
    if 'pot' in t['params']: ps += [{'pot': 20.0}]
    for p in ps:
        pp = {k: float(str(v).replace(',', '.')) for k, v in p.items()}
        py = W.clean(W.test_info(t['id'], pp, False))
        c = get(f'/api/wave?id={t["id"]}&sp=0&p={urllib.parse.quote(json.dumps(p))}')
        for k in ('wave', 'potf'):
            n += 1
            if not cmp(py[k], c[k]): bad += 1; print('DIF', t['id'], p, k, json.dumps(py[k])[:160], '|', json.dumps(c[k])[:160])
print('comparações:', n, 'diferenças:', bad)
