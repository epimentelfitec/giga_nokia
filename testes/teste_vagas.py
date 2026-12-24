"""FW2.0.9: vagas de link VXI-11 do instrumento (o vxi11_falso.py aceita só VXI_MAX_LINKS, padrão 4).
1) Reconectar muitas vezes não pode esgotar as vagas (cada link é fechado com destroy_link).
2) Com as vagas ocupadas por outro programa, o Conectar explica que é preciso desligar e ligar o instrumento."""
import socket, struct, time, testes.roda as roda
R = roda.req
CON = dict(dp='127.0.0.2', dl='127.0.0.3', sim=False, usebox=True)
ok = True
for k in range(8):
    c = R('POST', '/api/connect', CON)
    if 'erro' in c: print('reconectar', k + 1, 'FALHOU:', c['erro'][:160]); ok = False; break
print('1) 8 conexões seguidas:', 'OK' if ok else 'FALHOU')
R('POST', '/api/disconnect', {})
def rec(s):
    h = s.recv(4); n = struct.unpack('>I', h)[0] & 0x7FFFFFFF; d = b''
    while len(d) < n: d += s.recv(n - len(d))
    return d
def chamada(s, xid, prog, vers, proc, arg):
    m = struct.pack('>IIIIIIIIII', xid, 0, 2, prog, vers, proc, 0, 0, 0, 0) + arg
    s.sendall(struct.pack('>I', 0x80000000 | len(m)) + m); return rec(s)
presos = []
for k in range(4):                                   # outro programa ocupando as 4 vagas da fonte
    s = socket.create_connection(('127.0.0.2', 9101))
    r = chamada(s, k + 1, 0x0607AF, 1, 10, struct.pack('>IIII', 1, 0, 0, 5) + b'inst0\0\0\0')
    presos.append(s)
c = R('POST', '/api/connect', CON); e = c.get('erro', '')
ok2 = 'vagas de conex' in e and 'desligar e ligar' in e
print('2) vagas ocupadas:', 'OK' if ok2 else 'FALHOU', '|', e[:260])
for s in presos: s.close()
time.sleep(0.5)
c = R('POST', '/api/connect', CON)
ok3 = 'erro' not in c
print('3) vagas liberadas, conectar de novo:', 'OK' if ok3 else 'FALHOU', c.get('conn') or c.get('erro', '')[:200])
print('VAGAS:', 'OK' if ok and ok2 and ok3 else 'FALHOU')
