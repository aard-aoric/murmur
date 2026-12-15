"""A tiny fake MUD for offline tests: negotiates GMCP like Aardwolf, sends a little
coloured text and GMCP, and records what the client sends back (printed as JSON at the end)."""
import json, socket, sys, threading, time, zlib

IAC, DONT, DO, WONT, WILL, SB, SE = 255, 254, 253, 252, 251, 250, 240
GMCP, MCCP2, AARD, TTYPE = 201, 86, 102, 24

def sb(payload):
    return bytes([IAC, SB, GMCP]) + payload.encode() + bytes([IAC, SE])

class Link:
    """Sends to the client; after MCCP v2 starts everything goes through one zlib stream."""
    def __init__(self, conn):
        self.conn, self.z, self.lock = conn, None, threading.Lock()
    def send(self, data):
        with self.lock:
            if self.z:
                data = self.z.compress(data) + self.z.flush(zlib.Z_SYNC_FLUSH)
            self.conn.sendall(data)
    def start_compression(self):
        with self.lock:
            self.conn.sendall(bytes([IAC, SB, MCCP2, IAC, SE]))
            self.z = zlib.compressobj()

def main():
    srv = socket.socket()
    srv.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    srv.bind(("127.0.0.1", 0))
    srv.listen(1)
    print(srv.getsockname()[1], flush=True)          # first line: the port
    srv.settimeout(15)
    conn, _ = srv.accept()
    link = Link(conn)
    got = {"negotiation": [], "gmcp": [], "lines": [], "ttype": []}

    def reader():
        buf = b""
        while True:
            try:
                data = conn.recv(4096)
            except OSError:
                break
            if not data:
                break
            buf += data
            while True:   # pull complete telnet sequences / lines out of buf
                if buf[:1] == bytes([IAC]) and len(buf) >= 3 and buf[1] in (DO, DONT, WILL, WONT):
                    got["negotiation"].append([buf[1], buf[2]])
                    if buf[1] == DO and buf[2] == MCCP2:
                        link.start_compression()
                    buf = buf[3:]
                elif buf[:2] == bytes([IAC, SB]):
                    end = buf.find(bytes([IAC, SE]))
                    if end < 0: break
                    opt = buf[2]
                    msg = buf[3:end].decode(errors="replace"); buf = buf[end + 2:]
                    if opt == TTYPE:
                        got["ttype"].append(msg[1:]); continue   # IS <name>
                    got["gmcp"].append(msg)
                    if msg.startswith("Core.Supports.Set"):
                        link.send(sb('core.ping {}'))   # handler's first message: it runs fetch_all
                    elif msg == "request room":
                        link.send(sb('room.info { "num": 123, "name": "Test Room", "zone": "fake" }'))
                elif b"\n" in buf and not buf.startswith(bytes([IAC])):
                    line, buf = buf.split(b"\n", 1)
                    got["lines"].append(line.rstrip(b"\r").decode(errors="replace"))
                else:
                    break

    t = threading.Thread(target=reader, daemon=True)
    t.start()
    link.send(bytes([IAC, WILL, GMCP, IAC, WILL, MCCP2, IAC, WILL, AARD, IAC, DO, TTYPE]))
    for _ in range(3):   # terminal type, asked three times (name, ANSI, MTTS)
        link.send(bytes([IAC, SB, TTYPE, 1, IAC, SE]))
    link.send(bytes([IAC, SB, AARD, 100, 3, IAC, SE]))   # an Aardwolf 102 status message
    time.sleep(0.3)   # the client answers DO MCCP2: the rest is compressed
    link.send(b"\x1b[1;31mWelcome\x1b[0m to the fake MUD\r\n")
    link.send(b"You will now see prompts.\r\n")
    time.sleep(1.5)
    link.send(b"\x1b[31mSTYLED \x1b[1;32mgreen\x1b[0m\r\n\x1b[31mTSR \x1b[1;32mtwo\x1b[0m\r\n")
    link.send(b"SECRET LINE\r\nDynamic one\r\nDynamic two\r\nGROUP LINE\r\n" + b"x" * 40000 + b"\r\n")
    time.sleep(0.5)
    link.send(sb('char.vitals { "hp": 100, "mana": 50 }'))
    t.join(timeout=8)
    print(json.dumps(got), flush=True)

main()
