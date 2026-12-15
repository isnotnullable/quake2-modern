"""Crowd of scripted network clients for stress-test demos (protocol 34).

Connects N fake players to a Quake 2 server (stock game DLL, run with
"+set cheats 1"), gives them every weapon, and has them run around firing,
so a busy match can be recorded.  One extra client can record the match from
a flying camera (god mode, noclip) that keeps the biggest crowd in view, into a .dm2 that plays back with "demomap".

  fakebots.py --bots 32 --seconds 180 --record out.dm2 [--server 127.0.0.1:27910]

These are not bots in the game sense: they don't see the map.  Each one
picks another player, turns to face it (walls or not) and runs at it firing,
turning away when it gets stuck.  That is all a renderer
stress test needs: lots of players, rockets, rails, grenades and explosions.
Test tooling only: nothing here is shipped with the game.
"""
import argparse, math, os, random, re, select, socket, struct, sys, time

HERE = os.path.dirname(os.path.abspath(__file__))
SRC = os.path.join(HERE, '..', '..', 'qcommon', 'common.c')

PROTOCOL = 34
CLC_MOVE, CLC_USERINFO, CLC_STRINGCMD = 2, 3, 4
SVC_SERVERDATA = 12
BUTTON_ATTACK = 1
OOB = b'\xff\xff\xff\xff'


def load_chktbl():
    src = open(SRC).read()
    body = src[src.index('static byte chktbl[1024]'):]
    body = body[body.index('{') + 1:body.index('};')]
    return bytes(int(x, 16) for x in re.findall(r'0x[0-9a-fA-F]{2}', body))


CHKTBL = load_chktbl()
CRCTABLE = []
for i in range(256):
    c = i << 8
    for _ in range(8):
        c = ((c << 1) ^ 0x1021) if c & 0x8000 else (c << 1)
    CRCTABLE.append(c & 0xffff)


def crc_block(data):
    crc = 0xffff
    for b in data:
        crc = ((crc << 8) & 0xffff) ^ CRCTABLE[(crc >> 8) ^ b]
    return crc


def seq_crc_byte(base, sequence):
    p = sequence % (len(CHKTBL) - 4)
    chk = bytes(base[:60]) + CHKTBL[p:p + 4]
    crc = crc_block(chk)
    return (crc ^ sum(chk)) & 0xff


def delta_usercmd(frm, cmd):
    """MSG_WriteDeltaUsercmd. cmd = dict(angles, fwd, side, up, buttons, msec)."""
    bits = 0
    out = b''
    for i in range(3):
        if cmd['angles'][i] != frm['angles'][i]:
            bits |= 1 << i
    if cmd['fwd'] != frm['fwd']: bits |= 1 << 3
    if cmd['side'] != frm['side']: bits |= 1 << 4
    if cmd['up'] != frm['up']: bits |= 1 << 5
    if cmd['buttons'] != frm['buttons']: bits |= 1 << 6
    out += bytes([bits])
    for i in range(3):
        if bits & (1 << i):
            out += struct.pack('<h', cmd['angles'][i])
    if bits & 8: out += struct.pack('<h', cmd['fwd'])
    if bits & 16: out += struct.pack('<h', cmd['side'])
    if bits & 32: out += struct.pack('<h', cmd['up'])
    if bits & 64: out += bytes([cmd['buttons']])
    out += bytes([cmd['msec'], 0])
    return out


NULLCMD = dict(angles=(0, 0, 0), fwd=0, side=0, up=0, buttons=0, msec=0)

WEAPONS = ['rocket launcher', 'railgun', 'grenade launcher', 'hyperblaster',
           'rocket launcher', 'bfg10k', 'chaingun', 'railgun']
SKINS = ['male/grunt', 'male/viper', 'male/razor', 'male/sniper', 'male/cipher',
         'female/athena', 'female/venus', 'female/jezebel', 'female/stiletto',
         'cyborg/oni911', 'cyborg/ps9000', 'cyborg/tyr574']


class Client:
    def __init__(self, server, name, skin, spectator=False):
        self.server = server
        self.sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.sock.bind(('127.0.0.1', 0))
        self.sock.setblocking(False)
        self.qport = random.randint(1, 65535)
        self.name = name
        self.userinfo = '\\name\\%s\\skin\\%s\\rate\\25000\\msg\\1\\hand\\2\\spectator\\%d' % (
            name, skin, 1 if spectator else 0)
        self.state = 'challenge'
        self.out_seq = 1
        self.in_seq = 0
        self.in_rel_seq = 0
        self.rel_seq = 0
        self.rel_buf = b''
        self.pending = []
        self.last_rel_out = 0
        self.in_acked = 0
        self.in_rel_acked = 0
        self.spawncount = None
        self.cmds = [dict(NULLCMD)] * 3
        self.recorder = None
        self.last_send = 0
        self.t_state = time.time()
        self.yaw = random.uniform(0, 360)
        self.pitch = 0
        self.next_turn = 0
        self.fire = 0
        self.weapon = random.choice(WEAPONS)
        self.next_give = 0
        self.stuffed = set()
        self.origin = None
        self.delta_angles = (0, 0, 0)
        self.last_frame = -1
        self.acked_frame = -1
        self.last_origin = None
        self.check_at = 0
        self.wander_until = 0
        self.target = None
        self.others = []

    # ---- netchan ----
    def oob(self, text):
        self.sock.sendto(OOB + text.encode('latin-1'), self.server)

    def stringcmd(self, s):
        self.pending.append(bytes([CLC_STRINGCMD]) + s.encode('latin-1') + b'\0')

    def transmit(self, data):
        need_rel = (self.in_acked > self.last_rel_out and self.in_rel_acked != self.rel_seq)
        if not self.rel_buf and self.pending:
            self.rel_buf = b''.join(self.pending)[:1000]
            self.pending = []
            self.rel_seq ^= 1
            need_rel = True
        w1 = (self.out_seq & 0x7fffffff) | ((1 if need_rel else 0) << 31)
        w2 = (self.in_seq & 0x7fffffff) | (self.in_rel_seq << 31)
        pkt = struct.pack('<IIH', w1, w2, self.qport)
        if need_rel:
            pkt += self.rel_buf
            self.last_rel_out = self.out_seq
        pkt += data
        self.sock.sendto(pkt, self.server)
        self.out_seq += 1

    def receive(self):
        while True:
            try:
                pkt, _ = self.sock.recvfrom(65536)
            except BlockingIOError:
                return
            if pkt[:4] == OOB:
                self.on_oob(pkt[4:].decode('latin-1', 'replace'))
                continue
            if len(pkt) < 8:
                continue
            w1, w2 = struct.unpack('<II', pkt[:8])
            seq, rel = w1 & 0x7fffffff, w1 >> 31
            ack, rel_ack = w2 & 0x7fffffff, w2 >> 31
            if seq <= self.in_seq:
                continue
            self.in_acked = ack
            self.in_rel_acked = rel_ack
            if rel_ack == self.rel_seq:
                self.rel_buf = b''
            self.in_seq = seq
            if rel:
                self.in_rel_seq ^= 1
            self.on_message(pkt[8:])

    def on_oob(self, text):
        if text.startswith('challenge') and self.state == 'challenge':
            ch = text.split()[1]
            self.oob('connect %d %d %s "%s"\n' % (PROTOCOL, self.qport, ch, self.userinfo))
            self.state = 'connecting'
        elif text.startswith('client_connect') and self.state == 'connecting':
            self.state = 'new'
            self.stringcmd('new')
        elif text.startswith('print'):
            sys.stderr.write('%s: %s' % (self.name, text[6:]))

    def on_message(self, data):
        if self.recorder and (self.spawncount is not None or data[:1] == bytes([SVC_SERVERDATA])):
            # the sign-on's "cmd ..." stuffs would be sent to the demo server
            # on playback: blank them out (same length, "//" comments them)
            if data[:1] == bytes([SVC_SERVERDATA]):
                # as CL_Record_f writes it: servercount + 0x10000, attract loop
                sc = struct.unpack('<i', data[5:9])[0]
                data = data[:5] + struct.pack('<i', 0x10000 + sc) + b'\x01' + data[10:]
            rec = data.replace(b'cmd configstrings ', b'//  configstrings ').replace(b'cmd baselines ', b'//  baselines ')
            # "precache <n>" would make the playing client join the demo
            # server's game; plain "precache" is the demo form (CL_Precache_f)
            rec = re.sub(rb'precache (-?\d+)\n', lambda m: b'precache ' + b' ' * len(m.group(1)) + b'\n', rec)
            if not rec:
                rec = b'\x06'    # svc_nop: keeps the 10 Hz pacing (an empty block ends playback)
            self.recorder.write(struct.pack('<i', len(rec)) + rec)
        if data[:1] == bytes([SVC_SERVERDATA]) and self.spawncount is None:
            self.spawncount = struct.unpack('<i', data[5:9])[0]
        # the frame header: remember the frame for delta compression, and
        # read our own position from the player state that follows
        k = data.find(b'\x14')
        while 0 <= k and k + 11 <= len(data):
            fr, delta = struct.unpack('<ii', data[k + 1:k + 9])
            if fr > self.last_frame and (delta == -1 or self.last_frame - 16 <= delta <= self.last_frame):
                self.last_frame = fr
                p = k + 10
                if p < len(data):
                    p += 1 + data[p]
                if p + 3 < len(data) and data[p] == 17:
                    flags = struct.unpack('<H', data[p + 1:p + 3])[0]
                    p += 3
                    if flags & 1:
                        p += 1
                    if flags & 2 and p + 6 <= len(data):
                        self.origin = [v / 8.0 for v in struct.unpack('<hhh', data[p:p + 6])]
                        p += 6
                    if flags & 4: p += 6          # velocity
                    if flags & 8: p += 1          # pm_time
                    if flags & 16: p += 1         # pm_flags
                    if flags & 32: p += 2         # gravity
                    if flags & 64 and p + 6 <= len(data):
                        # the server adds these to our angles (spawn facing)
                        self.delta_angles = struct.unpack('<hhh', data[p:p + 6])
                break
            k = data.find(b'\x14', k + 1)
        # sign-on: answer the server's stuffed commands (found as text)
        for m in re.finditer(rb'(cmd configstrings -?\d+ \d+|cmd baselines -?\d+ \d+|precache -?\d+)\n', data):
            s = m.group(1).decode()
            if s in self.stuffed:
                continue
            self.stuffed.add(s)
            if s.startswith('cmd '):
                self.stringcmd(s[4:])
            else:
                self.stringcmd('begin %s' % s.split()[1])
                self.state = 'active'
                self.t_state = time.time()

    # ---- behaviour ----
    def think(self, now, spectator):
        if self.state == 'challenge':
            if now - self.last_send > 1.0:
                self.oob('getchallenge\n')
                self.last_send = now
            return
        if self.state == 'connecting':
            if now - self.last_send > 1.0:
                self.state = 'challenge'
            return
        if now - self.last_send < 0.025:
            return
        msec = min(250, max(1, int((now - self.last_send) * 1000)))
        self.last_send = now
        buttons = 0
        fwd = side = up = 0
        if self.state == 'active' and not spectator:
            if now > self.next_give:
                self.stringcmd('give all')
                self.stringcmd('use %s' % self.weapon)
                self.next_give = now + random.uniform(8, 15)
                if random.random() < 0.3:
                    self.weapon = random.choice(WEAPONS)
            # stuck against a wall: turn away for a moment
            if self.origin and now > self.check_at:
                if self.last_origin and sum((a - b) ** 2 for a, b in zip(self.origin, self.last_origin)) < 24 ** 2:
                    self.wander_until = now + random.uniform(0.6, 1.2)
                    self.yaw += random.choice((-1, 1)) * random.uniform(100, 170)
                self.last_origin = list(self.origin)
                self.check_at = now + 0.4
            if now > self.next_turn:
                self.target = random.choice(self.others) if self.others else None
                self.next_turn = now + random.uniform(1.0, 3.0)
                self.side_dir = random.choice((-1, 0, 1))
            tgt = self.target
            if now > self.wander_until and tgt is not None and tgt.origin and self.origin:
                # face another player (through walls or not) and close in
                dx, dy, dz = (tgt.origin[i] - self.origin[i] for i in range(3))
                dist = math.hypot(dx, dy) or 1
                self.yaw = math.degrees(math.atan2(dy, dx)) + random.uniform(-6, 6)
                self.pitch = -math.degrees(math.atan2(dz, dist)) + random.uniform(-3, 3)
            else:
                self.yaw += random.uniform(-4, 4)
            fwd = 400
            side = 200 * getattr(self, 'side_dir', 0)
            up = 200 if random.random() < 0.04 else 0
            self.fire = (self.fire + 1) % 8
            buttons = BUTTON_ATTACK if self.fire < 7 else 0
        elif self.state == 'active' and spectator:
            fwd, side, up = self.fly_camera(now)
        ang = (int(self.pitch * 65536 / 360) - self.delta_angles[0],
               int(self.yaw * 65536 / 360) - self.delta_angles[1], 0)
        ang = tuple(((a + 32768) & 0xffff) - 32768 for a in ang)
        cmd = dict(angles=ang, fwd=fwd, side=side, up=up, buttons=buttons, msec=msec)
        self.cmds = [self.cmds[1], self.cmds[2], cmd]
        # ask for deltas from the last frame we got, as a real client does:
        # full frames for 64 players don't fit protocol 34's 1400 bytes
        self.acked_frame = self.last_frame
        body = struct.pack('<i', self.last_frame)
        body += delta_usercmd(NULLCMD, self.cmds[0])
        body += delta_usercmd(self.cmds[0], self.cmds[1])
        body += delta_usercmd(self.cmds[1], self.cmds[2])
        chk = seq_crc_byte(body, self.out_seq)
        move = bytes([CLC_MOVE, chk]) + body
        self.transmit(move if self.state == 'active' else b'')


def fly_camera_impl(self, now):
    """Camera: a god-mode, noclip player that keeps the biggest crowd in view.
    It only goes where players have recently stood (so its view is not inside
    a wall or the lava), choosing a spot a few hundred units from the crowd."""
    if not getattr(self, 'cam_ready', False):
        if now - self.t_state > 1.5:
            self.stringcmd('god')
            self.stringcmd('noclip')
            self.cam_ready = True
            self.cam_pick = 0
            self.cam_spots = []
        return 0, 0, 0
    live = [b for b in self.others if b.origin]
    if not live or not self.origin:
        return 0, 0, 0
    # remember where players stand: known open space
    if int(now * 4) != getattr(self, 'cam_tick', 0):
        self.cam_tick = int(now * 4)
        for o in live:
            self.cam_spots.append((now, tuple(o.origin)))
        self.cam_spots = [sp for sp in self.cam_spots if now - sp[0] < 8]
    if now > self.cam_pick:
        def crowd(b):
            return sum(1 for o in live if sum((o.origin[i] - b.origin[i]) ** 2 for i in range(3)) < 500 ** 2)
        self.cam_focus = max(live, key=crowd)
        f = self.cam_focus.origin
        good = [sp[1] for sp in self.cam_spots
                if 200 ** 2 < sum((sp[1][i] - f[i]) ** 2 for i in range(3)) < 400 ** 2
                and abs(sp[1][2] - f[2]) < 160]
        if good:
            self.cam_spot = random.choice(good)
        self.cam_pick = now + 5
    near = [o for o in live if sum((o.origin[i] - self.cam_focus.origin[i]) ** 2 for i in range(3)) < 500 ** 2]
    c = [sum(o.origin[i] for o in near) / len(near) for i in range(3)]
    want = list(getattr(self, 'cam_spot', None) or self.origin)
    v = [(want[i] - self.origin[i]) * 3 for i in range(3)]
    vl = math.sqrt(sum(x * x for x in v))
    if vl > 800:
        v = [x * 800 / vl for x in v]
    # look at the crowd
    lx, ly, lz = (c[i] - self.origin[i] for i in range(3))
    self.yaw = math.degrees(math.atan2(ly, lx))
    self.pitch = -math.degrees(math.atan2(lz, math.hypot(lx, ly) or 1))
    # noclip moves along the view: split v over forward/right, rest up
    cy, sy = math.cos(math.radians(self.yaw)), math.sin(math.radians(self.yaw))
    cp, sp = math.cos(math.radians(self.pitch)), math.sin(math.radians(self.pitch))
    f = (cp * cy, cp * sy, -sp)
    r = (sy, -cy, 0)
    fm = sum(v[i] * f[i] for i in range(3))
    sm = sum(v[i] * r[i] for i in range(3))
    um = v[2] - f[2] * fm
    clamp = lambda x: max(-400, min(400, int(x)))
    return clamp(fm), clamp(sm), clamp(um)


Client.fly_camera = fly_camera_impl


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--server', default='127.0.0.1:27910')
    ap.add_argument('--bots', type=int, default=32)
    ap.add_argument('--seconds', type=float, default=180)
    ap.add_argument('--warmup', type=float, default=15, help='seconds of play before recording')
    ap.add_argument('--record', help='write a camera demo here')
    ap.add_argument('--seed', type=int, default=1)
    ap.add_argument('--weapons', help='comma-separated weapon names to use (default: a mix)')
    a = ap.parse_args()
    random.seed(a.seed)
    if a.weapons:
        WEAPONS[:] = a.weapons.split(',')
    host, port = a.server.split(':')
    server = (host, int(port))
    bots = [Client(server, 'bot%02d' % (i + 1), SKINS[i % len(SKINS)]) for i in range(a.bots)]
    for b in bots:
        b.others = [o for o in bots if o is not b]
    for i, b in enumerate(bots):
        b.last_send = time.time() + i * 0.05     # stagger the connects
    cam = None
    start = time.time()
    end = start + a.warmup + a.seconds
    while time.time() < end:
        now = time.time()
        if a.record and cam is None and now - start > a.warmup:
            cam = Client(server, 'camera', 'male/grunt')
            cam.others = bots
            cam.recorder = open(a.record, 'wb')
            sys.stderr.write('recording %s\n' % a.record)
            end = now + a.seconds
        clients = bots + ([cam] if cam else [])
        select.select([c.sock for c in clients], [], [], 0.005)
        for c in clients:
            c.receive()
            c.think(time.time(), c is cam)
        if int(now) % 10 == 0 and int(now) != getattr(main, 'last', 0):
            main.last = int(now)
            act = sum(1 for b in bots if b.state == 'active')
            sys.stderr.write('%5.0fs: %d/%d bots in game\n' % (now - start, act, len(bots)))
    if cam:
        cam.stringcmd('disconnect')
        cam.transmit(b'')
        cam.recorder.write(struct.pack('<i', -1))
        cam.recorder.close()
    for b in bots:
        b.stringcmd('disconnect')
        b.transmit(b'')


if __name__ == '__main__':
    main()
