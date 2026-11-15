#!/bin/bash
# Serves the assembled UT3 page (tools/web/page-assemble.sh; tools/dev/build-all.sh ends by assembling it) over
# HTTPS on every interface, for trying a build from another machine: https://<this machine's address>:8095/
#
#   tools/web/page-serve.sh [port]       stays in the foreground; stop it with Ctrl-C
#
# HTTPS because a browser gives a page its threads only on a trusted origin, which a plain LAN address is not.
# The certificate is the front end's development one (<frontend>/.ufront/certs/dev-cert.pem and dev-key.pem: made
# with mkcert for this machine's addresses, see the front end's "yarn serve --help"). The server reads the files
# as they are at each request, so a page assembled again is served at once.
set -eu
W=/home/ion/WorkUT3; FE=${UT3_FRONTEND:-$W/frontend}; PORT=${1:-8095}
source "$W/env.sh"
export HOME="$W/.native-home"
cd "$FE"
exec node packages/build/bin/ufront-serve.mjs --root "${UT3_BOOT_ROOT:-serve-web-ut3}" --tls --port "$PORT"
