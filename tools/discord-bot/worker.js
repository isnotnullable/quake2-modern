// Q2 Modern's Discord bot: a Cloudflare Worker that answers slash commands
// over Discord's HTTP interactions. It stores nothing and keeps no secret:
// Discord signs each request and the worker checks it with the
// application's public key (DISCORD_PUBLIC_KEY, a public value).
//
//   /q2 invite address:<ip:port>   a join link for that game
//   /q2 get                        where to get Q2 Modern and the game data
//
// Only the engine is linked to (this repository's GPL release); id's game
// data never is.

const SITE = 'https://isnotnullable.github.io/quake2-modern/';
const DOWNLOAD = 'https://github.com/isnotnullable/quake2-modern/releases/latest/download/quake2-modern-windows-x86.zip';

// Discord constants
const PING = 1, COMMAND = 2;
const PONG = 1, MESSAGE = 4;
const EPHEMERAL = 64;
const ACTION_ROW = 1, BUTTON = 2, LINK = 5;

function hexToBytes(hex) {
  if (!/^([0-9a-fA-F]{2})+$/.test(hex)) return null;
  const out = new Uint8Array(hex.length / 2);
  for (let i = 0; i < out.length; i++) out[i] = parseInt(hex.substr(i * 2, 2), 16);
  return out;
}

export async function verify(publicKeyHex, signatureHex, timestamp, body) {
  const key = hexToBytes(publicKeyHex || '');
  const sig = hexToBytes(signatureHex || '');
  if (!key || key.length !== 32 || !sig || sig.length !== 64 || !timestamp) return false;
  try {
    const k = await crypto.subtle.importKey('raw', key, { name: 'Ed25519' }, false, ['verify']);
    return await crypto.subtle.verify('Ed25519', k, sig, new TextEncoder().encode(timestamp + body));
  } catch {
    return false;
  }
}

// host:port with a name or IPv4 host, as the game's own check (DRPC_ValidHostPort)
export function validAddress(a) {
  const m = /^([A-Za-z0-9.-]{1,253}):(\d{1,5})$/.exec(a || '');
  if (!m) return false;
  const port = Number(m[2]);
  if (port < 1 || port > 65535) return false;
  if (/^[.-]|[.-]$|\.\./.test(m[1])) return false;
  return !isPrivate(m[1]);
}

function isPrivate(host) {
  const m = /^(\d+)\.(\d+)\.(\d+)\.(\d+)$/.exec(host);
  if (!m) return host === 'localhost' || host.endsWith('.local');
  const [a, b] = [Number(m[1]), Number(m[2])];
  return a === 10 || a === 127 || a === 0 || (a === 192 && b === 168) ||
    (a === 172 && b >= 16 && b <= 31) || (a === 169 && b === 254) || (a === 100 && b >= 64 && b <= 127);
}

function buttons(list) {
  return [{ type: ACTION_ROW, components: list.map(([label, url]) => ({ type: BUTTON, style: LINK, label, url })) }];
}

function reply(content, components, ephemeral) {
  const data = { content, allowed_mentions: { parse: [] } };
  if (components) data.components = components;
  if (ephemeral) data.flags = EPHEMERAL;
  return json({ type: MESSAGE, data });
}

function json(obj, status = 200) {
  return new Response(JSON.stringify(obj), { status, headers: { 'content-type': 'application/json' } });
}

export function handle(interaction) {
  if (interaction.type === PING) return json({ type: PONG });
  if (interaction.type !== COMMAND || interaction.data?.name !== 'q2') return reply('Unknown command.', null, true);

  const sub = interaction.data.options?.[0];
  if (sub?.name === 'invite') {
    const addr = String(sub.options?.find(o => o.name === 'address')?.value || '').trim();
    if (!validAddress(addr))
      return reply('That isn\'t a public `ip:port`. In Q2 Modern, type `invite` in the console to copy your game\'s link, or `portmap` to see your address.', null, true);
    const link = SITE + 'join/#' + addr;
    return reply(`**Join my Quake II game** at \`${addr}\`.\nNo Q2 Modern yet? The page has the download; it finds your own copy of Quake II.`,
      buttons([['Join game', link], ['Get Q2 Modern', SITE]]));
  }
  if (sub?.name === 'get') {
    return reply('**Q2 Modern** is a free, open source Quake II engine. You need your own copy of Quake II (Steam or GOG); Q2 Modern finds it on first run.',
      buttons([['Download for Windows', DOWNLOAD], ['About and game data', SITE + '#game-data']]));
  }
  return reply('Try `/q2 invite` or `/q2 get`.', null, true);
}

export default {
  async fetch(request, env) {
    if (request.method !== 'POST') return new Response('Q2 Modern Discord bot', { status: 200 });
    const body = await request.text();
    const ok = await verify(env.DISCORD_PUBLIC_KEY, request.headers.get('x-signature-ed25519'),
      request.headers.get('x-signature-timestamp'), body);
    if (!ok) return new Response('bad signature', { status: 401 });
    let interaction;
    try { interaction = JSON.parse(body); } catch { return new Response('bad request', { status: 400 }); }
    return handle(interaction);
  },
};
