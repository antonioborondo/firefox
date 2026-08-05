#!/bin/bash
# Send a raw push to a WNS channel, with diagnostics at every step.
#
#   WNS_SECRET='<client secret value>' ./send.sh '<channel uri>' ['message']
#
# The URI must be quoted: it contains characters the shell would otherwise eat.

set -u

TENANT="${WNS_TENANT:-6b9d8cc8-e107-4f4e-8b0a-75490f341eac}"
CLIENT="${WNS_CLIENT:-4a33cfbf-2f2f-4957-9376-3485e0e33e7d}"
URI="${1:-}"
BODY="${2:-hello}"

if [ -z "$URI" ]; then
  echo "usage: WNS_SECRET='...' $0 '<channel uri>' [message]" >&2
  exit 2
fi
if [ -z "${WNS_SECRET:-}" ]; then
  echo "ERROR: set WNS_SECRET to the client secret VALUE (not its id)" >&2
  exit 2
fi
case "$URI" in
  https://*.notify.windows.com/*) ;;
  *) echo "ERROR: that does not look like a WNS channel uri:" >&2
     echo "       $URI" >&2
     exit 2 ;;
esac

echo "tenant : $TENANT"
echo "client : $CLIENT"
echo "uri    : ${#URI} chars, ${URI:0:48}..."
echo

echo "--- 1. getting an access token ---"
TOKEN_JSON=$(curl -sS -X POST \
  "https://login.microsoftonline.com/$TENANT/oauth2/v2.0/token" \
  -d grant_type=client_credentials \
  -d "client_id=$CLIENT" \
  --data-urlencode "client_secret=$WNS_SECRET" \
  -d 'scope=https://wns.windows.com/.default')

if command -v jq >/dev/null 2>&1; then
  TOK=$(printf '%s' "$TOKEN_JSON" | jq -r '.access_token // empty')
  ERR=$(printf '%s' "$TOKEN_JSON" | jq -r '.error // empty')
else
  TOK=$(printf '%s' "$TOKEN_JSON" | sed -n 's/.*"access_token":"\([^"]*\)".*/\1/p')
  ERR=$(printf '%s' "$TOKEN_JSON" | sed -n 's/.*"error":"\([^"]*\)".*/\1/p')
fi

if [ -z "$TOK" ]; then
  echo "FAILED to get a token."
  echo "  error: ${ERR:-<none>}"
  printf '%s\n' "$TOKEN_JSON" | head -c 600
  echo
  echo
  echo "  invalid_client        -> wrong secret, or you used the secret ID"
  echo "                           instead of the secret VALUE"
  echo "  unauthorized_client   -> the app registration is not multi-tenant"
  exit 1
fi
echo "ok, token is ${#TOK} chars"
echo

echo "--- 2. sending ---"
RESPONSE=$(curl -sS -i -X POST "$URI" \
  -H "Authorization: Bearer $TOK" \
  -H "X-WNS-Type: wns/raw" \
  -H "X-WNS-RequestForStatus: true" \
  -H "Content-Type: application/octet-stream" \
  --data-binary "$BODY")

printf '%s\n' "$RESPONSE" | tr -d '\r' | grep -iE '^HTTP|^X-WNS|^MS-CV'
echo

STATUS=$(printf '%s' "$RESPONSE" | tr -d '\r' | sed -n '1s/.* \([0-9][0-9][0-9]\) .*/\1/p')
case "$STATUS" in
  200) echo "SENT. If nothing was running, Windows should start it in ~20-30s." ;;
  403) echo "403: the token does not match the app that owns this channel."
       echo "     Almost always the wrong Object ID: createChannel needs the"
       echo "     SERVICE PRINCIPAL object id (Enterprise applications), not"
       echo "     the app registration's." ;;
  404|410) echo "$STATUS: the channel is gone. Create a fresh one." ;;
  406) echo "406: throttled by WNS. It should be a 429; it is a known WNS bug." ;;
  *)   echo "unexpected status: ${STATUS:-<none>}" ;;
esac
