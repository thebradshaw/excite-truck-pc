# Network Play relay on Cloudflare (free)

This is the default server for Network Play. It only passes messages between players in the same
game and keeps the open games list; it stores nothing. The free Workers plan is enough.

## Automatic deploys (recommended, one-time setup of about 5 minutes)

GitHub uploads the relay to Cloudflare by itself whenever this folder changes on `main`
(`.github/workflows/deploy-relay.yml`). It needs one secret (two if you have several Cloudflare
accounts):

1. Make a free Cloudflare account at https://dash.cloudflare.com/sign-up if you don't have one.
2. **API token:** https://dash.cloudflare.com/profile/api-tokens > *Create Token* > use the
   **Edit Cloudflare Workers** template > *Continue to summary* > *Create Token*. Copy it.
3. In GitHub: the repository > *Settings* > *Secrets and variables* > *Actions* >
   *New repository secret*. Add the token as `EXCITE_TOKEN_ONLINE`.
4. Only if the token can see more than one Cloudflare account: on https://dash.cloudflare.com
   open *Workers & Pages*, copy the Account ID from the right-hand column, and add it as the
   secret `CLOUDFLARE_ACCOUNT_ID`.
5. First deploy: the repository > *Actions* > *Deploy Network Play relay* > *Run workflow*.
   The log ends with the address, like `https://excite-netplay.<your-name>.workers.dev`.

The launcher uses it as `wss://excite-netplay.<your-name>.workers.dev`. Put that address in
`ET_NETPLAY_SERVER` in `launcher/CMakeLists.txt` so every build has it built in and players never
type it. (The address stays the same across deploys.)

## By hand (backup)

Install Node.js LTS from https://nodejs.org, then double-click `deploy-windows.bat`, or run in
this folder:

    npx wrangler login
    npx wrangler deploy

## Testing locally

`npx wrangler dev`, then `netplay_test ws://127.0.0.1:8787` (the same checks as the C++ relay).
