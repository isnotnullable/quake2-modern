// Tests for worker.js with a generated key pair: node tools/discord-bot/test.mjs
import worker, { validAddress } from './worker.js';

let fails = 0, n = 0;
const check = (ok, what) => { n++; if (!ok) { fails++; console.log('FAIL', what); } };

const kp = await crypto.subtle.generateKey({ name: 'Ed25519' }, true, ['sign', 'verify']);
const pub = Buffer.from(await crypto.subtle.exportKey('raw', kp.publicKey)).toString('hex');
const env = { DISCORD_PUBLIC_KEY: pub };

async function call(obj, { tamper = false, sign = true } = {}) {
  const body = JSON.stringify(obj);
  const ts = String(Math.floor(Date.now() / 1000));
  const sig = Buffer.from(await crypto.subtle.sign('Ed25519', kp.privateKey, new TextEncoder().encode(ts + body))).toString('hex');
  const headers = { 'x-signature-timestamp': ts };
  if (sign) headers['x-signature-ed25519'] = sig;
  const req = new Request('https://bot.example/', { method: 'POST', headers, body: tamper ? body.replace('}', ',"x":1}') : body });
  const res = await worker.fetch(req, env);
  return { status: res.status, json: res.status === 200 ? await res.json() : null };
}
const cmd = (sub, opts) => ({ type: 2, data: { name: 'q2', options: [{ type: 1, name: sub, options: opts }] } });

let r = await call({ type: 1 });
check(r.status === 200 && r.json.type === 1, 'ping answered with pong');
check((await call({ type: 1 }, { sign: false })).status === 401, 'unsigned request refused');
check((await call({ type: 1 }, { tamper: true })).status === 401, 'tampered body refused');
check((await worker.fetch(new Request('https://bot.example/', { method: 'POST', body: '{}' }), {})).status === 401, 'no key configured refuses');

r = await call(cmd('invite', [{ name: 'address', type: 3, value: '203.0.113.5:27910' }]));
const d = r.json?.data;
check(r.json?.type === 4 && !d.flags, 'invite answered publicly');
const urls = d?.components?.[0]?.components?.map(b => b.url) || [];
check(urls[0] === 'https://isnotnullable.github.io/quake2-modern/join/#203.0.113.5:27910', 'join button points to the invite page');
check(urls[1] === 'https://isnotnullable.github.io/quake2-modern/', 'get button points to the site');
check(d?.allowed_mentions?.parse?.length === 0, 'no mentions');

for (const bad of ['192.168.1.5:27910', '10.0.0.1:1', 'evil:1;quit', 'x:0', 'x:70000', '@everyone:1', 'a..b:5', '']) {
  r = await call(cmd('invite', [{ name: 'address', type: 3, value: bad }]));
  check(r.json?.data?.flags === 64 && !r.json.data.components, `bad address "${bad}" refused privately`);
}
check(validAddress('my.host.net:27910'), 'host names accepted');

r = await call(cmd('get'));
check(r.json?.data?.components?.[0]?.components?.[0]?.url.endsWith('quake2-modern-windows-x64.zip'), 'get offers the download');
r = await call({ type: 2, data: { name: 'other' } });
check(r.json?.data?.flags === 64, 'unknown command answered privately');

console.log(`${n} checks, ${fails} failed`);
process.exit(fails ? 1 : 0);
