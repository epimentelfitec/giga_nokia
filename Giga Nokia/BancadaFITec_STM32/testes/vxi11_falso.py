"""Instrumentos falsos (fonte DP2031 e carga DL3031) por VXI-11 (portmapper 111 + canal core), para testar o cliente da placa no PC.
Fonte em 127.0.0.2, carga em 127.0.0.3. Modelo: carga ligada na fonte por 150 mΩ (jiga), fonte em Parallel (CH1 e CH2 dividem a corrente)."""
import socket, struct, threading, sys, random
R_FIO = 0.150
EST = dict(v=0.0, i=1.0, on=False, ovp=33.0, ocp=6.5, v3=0.0, on3=False, dl_f='CURR', dl_i=0.0, dl_p=0.0, dl_ilim=6.0, dl_on=False)
ERR = {'dp': [], 'dl': []}
def eletrico():
    vf = EST['v'] if EST['on'] else 0.0
    if not (EST['dl_on'] and vf > 0.5): return vf, 0.0, vf
    if EST['dl_f'] == 'CURR': i = EST['dl_i']
    else: i = min(EST['dl_p'] / max(vf - R_FIO * 1, 0.5), EST['dl_ilim'])
    i = min(i, 2 * EST['i'])                    # Parallel: limite por canal × 2
    return vf, i, vf - i * R_FIO
def scpi(dev, cmd):
    c = cmd.strip(); u = c.upper()
    if dev == 'dp':
        if u == '*IDN?': return 'RIGOL TECHNOLOGIES,DP2031,DP2A000FALSO,00.01.05'
        if u == '*CLS': ERR['dp'].clear(); return None
        if u.startswith(':SYST') and u.endswith('ERR?') or u.startswith(':SYSTEM:ERROR?'): return ERR['dp'].pop(0) if ERR['dp'] else '0,"No error"'
        if u.startswith(':APPLY CH1,'): _, v, i = c.split(',');  EST['v'], EST['i'] = float(v), float(i); return None if float(i) <= 3.2 else ERR['dp'].append('-222,"Data out of range"')
        if u.startswith(':APPLY CH3,'): EST['v3'] = float(c.split(',')[1]); return None
        if u.startswith(':OUTPUT:STATE CH1,'): EST['on'] = u.endswith('ON'); return None
        if u.startswith(':OUTPUT:STATE CH3,'): EST['on3'] = u.endswith('ON'); return None
        if u.startswith(':OUTPUT:OVP:VALUE CH1,'): EST['ovp'] = float(c.split(',')[1]); return None
        if u.startswith(':OUTPUT:OCP:VALUE CH1,'):
            x = float(c.split(',')[1])
            if x > 6.2: ERR['dp'].append('-222,"Data out of range"')
            else: EST['ocp'] = x
            return None
        if u.startswith(':OUTPUT:OVP:STATE') or u.startswith(':OUTPUT:OCP:STATE'): return None
        vf, i, _ = eletrico()
        if u == ':MEASURE:VOLTAGE? CH1': return f'{vf + random.gauss(0, 0.001):.4f}'
        if u in (':MEASURE:CURRENT? CH1', ':MEASURE:CURRENT? CH2'): return f'{i / 2:.4f}'
        if u in (':MEASURE:ALL? CH1', ':MEASURE:ALL? CH2'):
            ic = i / 2; vv = vf if u.endswith('CH1') else vf; return f'{vv:.4f},{ic:.4f},{vv * ic:.4f}'
        if u == ':OUTPUT:PAIR?': return 'PAR'
        ERR['dp'].append('-113,"Undefined header"'); return '' if u.endswith('?') else None
    else:
        if u == '*IDN?': return 'RIGOL TECHNOLOGIES,DL3031,DL3A000FALSO,00.01.02'
        if u == '*CLS': ERR['dl'].clear(); return None
        if u.startswith(':SYST') and 'ERR' in u: return ERR['dl'].pop(0) if ERR['dl'] else '0,"No error"'
        if u.startswith(':SOURCE:FUNCTION'): EST['dl_f'] = 'CURR' if 'CURR' in u.split()[-1] else 'POW'; return None
        if u.startswith(':SOURCE:CURRENT:LEVEL:IMMEDIATE'): EST['dl_i'] = float(c.split()[-1]); return None
        if u.startswith(':SOURCE:POWER:LEVEL:IMMEDIATE'): EST['dl_p'] = float(c.split()[-1]); return None
        if u.startswith(':SOURCE:POWER:ILIM'): EST['dl_ilim'] = float(c.split()[-1]); return None
        if u.startswith(':SOURCE:INPUT:STATE'): EST['dl_on'] = u.endswith('ON'); return None
        _, i, vl = eletrico()
        if u == ':MEASURE:VOLTAGE?': return f'{vl + random.gauss(0, 0.0008):.4f}'
        if u == ':MEASURE:CURRENT?': return f'{i:.4f}'
        if u == ':MEASURE:VOLTAGE?;:MEASURE:CURRENT?': return f'{vl:.4f};{i:.4f}'
        ERR['dl'].append('-113,"Undefined header"'); return '' if u.endswith('?') else None

def recv_rec(s):
    dados = b''
    while True:
        h = b''
        while len(h) < 4:
            x = s.recv(4 - len(h))
            if not x: return None
            h += x
        n = struct.unpack('>I', h)[0]; ult = n & 0x80000000; n &= 0x7FFFFFFF
        while n:
            x = s.recv(n)
            if not x: return None
            dados += x; n -= len(x)
        if ult: return dados
def resp(s, xid, corpo):
    m = struct.pack('>IIIIII', xid, 1, 0, 0, 0, 0) + corpo
    s.sendall(struct.pack('>I', 0x80000000 | len(m)) + m)
def pad(b): return b + b'\0' * ((4 - len(b) % 4) % 4)
def atende(s, dev, porta_core):
    fila = []
    try:
        while True:
            r = recv_rec(s)
            if r is None: return
            xid, mt, rv, prog, vers, proc = struct.unpack('>IIIIII', r[:24])
            cl = struct.unpack('>I', r[28:32])[0]; off = 32 + ((cl + 3) & ~3)
            vl = struct.unpack('>I', r[off + 4:off + 8])[0]; off += 8 + ((vl + 3) & ~3); a = r[off:]
            if prog == 100000 and proc == 3: resp(s, xid, struct.pack('>I', porta_core)); continue
            if proc == 10: resp(s, xid, struct.pack('>IIII', 0, 7, 0, 1024)); continue
            if proc == 11:
                lid, tmo, lk, fl, n = struct.unpack('>IIIII', a[:20]); txt = a[20:20 + n].decode()
                for cmd in txt.strip().split('\n'):
                    rr = scpi(dev, cmd)
                    if rr is not None: fila.append(rr)
                resp(s, xid, struct.pack('>II', 0, n)); continue
            if proc == 12:
                if not fila: resp(s, xid, struct.pack('>III', 15, 0, 0)); continue   # tempo esgotado: nada a ler
                d = (fila.pop(0) + '\n').encode(); resp(s, xid, struct.pack('>III', 0, 4, len(d)) + pad(d)); continue
            if proc == 15: fila.clear(); resp(s, xid, struct.pack('>I', 0)); continue
            if proc == 23: resp(s, xid, struct.pack('>I', 0)); continue
            resp(s, xid, struct.pack('>I', 8))
    except (ConnectionResetError, BrokenPipeError): return
def servidor(ip, porta, dev, porta_core):
    ls = socket.socket(); ls.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1); ls.bind((ip, porta)); ls.listen(8)
    while True:
        s, _ = ls.accept(); threading.Thread(target=atende, args=(s, dev, porta_core), daemon=True).start()
for ip, dev, core in (('127.0.0.2', 'dp', 9101), ('127.0.0.3', 'dl', 9102)):
    threading.Thread(target=servidor, args=(ip, 111, dev, core), daemon=True).start()
    threading.Thread(target=servidor, args=(ip, core, dev, core), daemon=True).start()
print('instrumentos falsos no ar', flush=True)
threading.Event().wait()
