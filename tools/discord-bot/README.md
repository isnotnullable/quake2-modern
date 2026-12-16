# Discord bot

Q2 Modern's Discord bot, so friends can join a game and get Q2 Modern from a
Discord chat. It runs as a [Cloudflare Worker](https://developers.cloudflare.com/workers/)
on the free plan, so it needs no PC of yours left on. It is public: any
server can add it, and people can add it to their own account to use it in
DMs.

| Command | What it posts |
|---|---|
| `/q2 invite address:<ip:port>` | "Join my Quake II game" with two buttons: **Join game** (the [invite page](../../site/join/index.html) for that address) and **Get Q2 Modern** |
| `/q2 get` | The Windows download and the page on getting Quake II's game data |

How it works: Discord sends each slash command to the worker over HTTPS
([interactions](https://discord.com/developers/docs/interactions/receiving-and-responding)),
signed. The worker checks the signature with the application's **public
key**, answers, and stores nothing. It uses only `applications.commands`, so
it never reads messages and needs no bot token at run time. Addresses are
checked like the game checks them: a public `host:port` only.

Only the engine is linked to (this repository's GPL release). id's game data
never is.

## Setting it up (once, on your PC)

You need [Node.js](https://nodejs.org) and a free
[Cloudflare account](https://dash.cloudflare.com/sign-up). In PowerShell:

1. **Put the public key in `wrangler.toml`.** Developer Portal > q2-modern >
   General Information > Public Key; paste it as `DISCORD_PUBLIC_KEY`.
   It's public, so it can be committed.
2. **Deploy the worker.**

       cd tools\discord-bot
       npx wrangler login
       npx wrangler deploy

   It prints the worker's address, like
   `https://q2modern-bot.<your-subdomain>.workers.dev`.
3. **Point Discord at it.** Developer Portal > General Information >
   Interactions Endpoint URL: paste that address and save. Discord sends a
   test request; it saves only if the worker answers it.
4. **Register the command.** Developer Portal > Bot > Reset Token, copy it,
   then:

       $env:DISCORD_BOT_TOKEN = "<the token>"
       node register.mjs
       Remove-Item Env:DISCORD_BOT_TOKEN

   It should print `200`. The token isn't saved anywhere; reset it again
   if you like, the worker doesn't use it.
5. **Make it addable.** Developer Portal > Installation: tick
   **Guild Install** and **User Install**, scope `applications.commands`
   only, and use the Discord Provided Link. Bot > **Public Bot** on.
   Share the install link.

## Testing

    node tools/discord-bot/test.mjs

Signs requests with a generated key and checks the ping, refused unsigned
and changed requests, the invite and get answers, and bad addresses (private,
out of range, command-like) answered privately. CI runs it on every push.
