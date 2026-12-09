#!/usr/bin/env bash
# Smoke test: build the server, start it on a free port and check every route with curl.
set -uo pipefail
cd "$(dirname "$0")"

make -s server || exit 1
PORT=${PORT:-8099}
rm -rf data
./server "$PORT" > server.log 2>&1 &
SERVER=$!
JAR=$(mktemp)
trap 'kill $SERVER 2>/dev/null; rm -f "$JAR"' EXIT
sleep 0.5

BASE="http://127.0.0.1:$PORT"
fail=0
check() {   # description expected actual
    if [ "$2" = "$3" ]; then echo "PASS  $1"; else echo "FAIL  $1 (expected $2, got $3)"; fail=1; fi
}
code() { curl -s --noproxy '*' -o /dev/null -w '%{http_code}' "$@"; }
body() { curl -s --noproxy '*' "$@"; }

check "GET / returns the login page"              200 "$(code "$BASE/")"
check "the response starts with the page itself"  "<!DOCTYPE html>" "$(body "$BASE/" | head -c 15)"
check "static image is served"                    200 "$(code "$BASE/static/lion_sleeping.jpg")"
check "path traversal in /static is refused"      404 "$(code --path-as-is "$BASE/static/../router.c")"
check "unknown route returns 404"                 404 "$(code "$BASE/nope")"

check "register"                                  200 "$(code -d 'username=alice&password=secret123' "$BASE/register")"
check "register the same name again"              409 "$(code -d 'username=alice&password=other123' "$BASE/register")"
check "register with an invalid name"             400 "$(code -d 'username=../evil&password=secret123' "$BASE/register")"
check "register with a short password"            400 "$(code -d 'username=bob&password=123' "$BASE/register")"
check "password is stored hashed"                 0   "$(grep -c 'secret123' data/users.txt)"

check "login with a wrong password"               403 "$(code -d 'username=alice&password=wrong999' "$BASE/login")"
check "profile without a session redirects"       303 "$(code "$BASE/profile")"
check "login"                                     303 "$(code -c "$JAR" -d 'username=alice&password=secret123' "$BASE/login")"
check "profile with the session"                  200 "$(code -b "$JAR" "$BASE/profile")"
check "update the bio"                            200 "$(code -b "$JAR" --data-urlencode 'bio=<b>Hi</b> & welcome' "$BASE/update_profile")"
check "bio is shown HTML-escaped"                 1   "$(body -b "$JAR" "$BASE/profile" | grep -c '&lt;b&gt;Hi&lt;/b&gt; &amp; welcome')"
check "update without a session redirects"        303 "$(code --data-urlencode 'bio=x' "$BASE/update_profile")"
check "logout"                                    303 "$(code -b "$JAR" -c "$JAR" "$BASE/logout")"
check "profile after logout redirects"            303 "$(code -b "$JAR" "$BASE/profile")"

# 50 parallel requests: every one must be answered
ok=$(for i in $(seq 50); do curl -s --noproxy '*' -o /dev/null -w '%{http_code}\n' "$BASE/" & done | grep -c 200)
check "50 parallel requests"                      50  "$ok"

exit $fail
