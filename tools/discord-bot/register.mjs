// Registers the /q2 command with Discord (run once, and again after changing
// commands.json). The bot token is read from the environment and never saved:
//   $env:DISCORD_BOT_TOKEN = "..."; node register.mjs     (PowerShell)
import { readFileSync } from 'node:fs';

const APP_ID = process.env.DISCORD_APP_ID || '1582584593607819356';
const token = process.env.DISCORD_BOT_TOKEN;
if (!token) { console.error('Set DISCORD_BOT_TOKEN first.'); process.exit(1); }
const commands = JSON.parse(readFileSync(new URL('./commands.json', import.meta.url)));
const res = await fetch(`https://discord.com/api/v10/applications/${APP_ID}/commands`, {
  method: 'PUT',
  headers: { 'content-type': 'application/json', authorization: `Bot ${token}` },
  body: JSON.stringify(commands),
});
console.log(res.status, await res.text());
process.exit(res.ok ? 0 : 1);
