#!/usr/bin/env python3
"""One-time sign-in for CompuScribe ESP32 cloud backup to Dropbox or Google Drive.

Run this on a computer with a web browser (not on the board). It opens the
service's consent page, then prints the lines to add to data/config.txt.
Standard library only; nothing is stored on this computer.

  python3 cloud_auth.py dropbox  --client-id APP_KEY
  python3 cloud_auth.py gdrive   --client-id ID --client-secret SECRET

See docs/CLOUD_BACKUP.md for how to create the Dropbox app / Google OAuth client.
"""
import argparse
import base64
import hashlib
import http.server
import json
import secrets
import sys
import threading
import urllib.error
import urllib.parse
import urllib.request
import webbrowser


def post_form(url, fields):
    data = urllib.parse.urlencode(fields).encode()
    req = urllib.request.Request(url, data=data, headers={"Content-Type": "application/x-www-form-urlencoded"})
    try:
        with urllib.request.urlopen(req, timeout=30) as r:
            return json.load(r)
    except urllib.error.HTTPError as e:
        sys.exit(f"The service refused the request ({e.code}): {e.read().decode(errors='replace')}")


def pkce_pair():
    verifier = base64.urlsafe_b64encode(secrets.token_bytes(48)).rstrip(b"=").decode()
    challenge = base64.urlsafe_b64encode(hashlib.sha256(verifier.encode()).digest()).rstrip(b"=").decode()
    return verifier, challenge


def dropbox_auth_url(client_id, challenge):
    return "https://www.dropbox.com/oauth2/authorize?" + urllib.parse.urlencode({
        "client_id": client_id,
        "response_type": "code",
        "code_challenge": challenge,
        "code_challenge_method": "S256",
        "token_access_type": "offline",  # this is what makes Dropbox issue a refresh token
    })


def google_auth_url(client_id, redirect_uri, state):
    return "https://accounts.google.com/o/oauth2/v2/auth?" + urllib.parse.urlencode({
        "client_id": client_id,
        "redirect_uri": redirect_uri,
        "response_type": "code",
        "scope": "https://www.googleapis.com/auth/drive.file",  # only files this app creates
        "access_type": "offline",
        "prompt": "consent",  # always return a refresh token
        "state": state,
    })


def dropbox(args):
    verifier, challenge = pkce_pair()
    url = dropbox_auth_url(args.client_id, challenge)
    print("Opening Dropbox in your browser. Allow access, then copy the code it shows.\n" + url + "\n")
    webbrowser.open(url)
    code = input("Paste the code here: ").strip()
    tok = post_form("https://api.dropboxapi.com/oauth2/token", {
        "code": code, "grant_type": "authorization_code",
        "code_verifier": verifier, "client_id": args.client_id})
    if "refresh_token" not in tok:
        sys.exit("No refresh token came back. In the Dropbox app console, check the app's permissions "
                 "(files.content.write) and try again.")
    print("\nAdd these lines to data/config.txt:\n")
    print("cloud_provider=dropbox")
    print(f"cloud_client_id={args.client_id}")
    print(f"cloud_refresh_token={tok['refresh_token']}")


def gdrive(args):
    state = secrets.token_urlsafe(16)
    result = {}
    done = threading.Event()

    class Handler(http.server.BaseHTTPRequestHandler):
        def do_GET(self):
            q = urllib.parse.parse_qs(urllib.parse.urlparse(self.path).query)
            if "code" in q or "error" in q:
                result.update({k: v[0] for k, v in q.items()})
                self.send_response(200)
                self.send_header("Content-Type", "text/plain; charset=utf-8")
                self.end_headers()
                self.wfile.write(b"CompuScribe: signed in. You can close this tab and return to the terminal.")
                done.set()
            else:
                self.send_response(404)
                self.end_headers()

        def log_message(self, *a):
            pass

    server = http.server.HTTPServer(("127.0.0.1", 0), Handler)
    redirect = f"http://127.0.0.1:{server.server_port}"
    threading.Thread(target=server.serve_forever, daemon=True).start()
    url = google_auth_url(args.client_id, redirect, state)
    print("Opening Google in your browser. Sign in and allow access.\n" + url + "\n")
    webbrowser.open(url)
    if not done.wait(300):
        sys.exit("Timed out waiting for the browser.")
    server.shutdown()
    if "error" in result or result.get("state") != state:
        sys.exit(f"Sign-in failed: {result.get('error', 'state mismatch')}")
    tok = post_form("https://oauth2.googleapis.com/token", {
        "code": result["code"], "client_id": args.client_id, "client_secret": args.client_secret,
        "redirect_uri": redirect, "grant_type": "authorization_code"})
    if "refresh_token" not in tok:
        sys.exit("No refresh token came back. Remove CompuScribe at myaccount.google.com/permissions and try again.")
    print("\nAdd these lines to data/config.txt:\n")
    print("cloud_provider=gdrive")
    print(f"cloud_client_id={args.client_id}")
    print(f"cloud_client_secret={args.client_secret}")
    print(f"cloud_refresh_token={tok['refresh_token']}")


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = p.add_subparsers(dest="service", required=True)
    d = sub.add_parser("dropbox")
    d.add_argument("--client-id", required=True, help="the Dropbox app key")
    g = sub.add_parser("gdrive")
    g.add_argument("--client-id", required=True)
    g.add_argument("--client-secret", required=True)
    args = p.parse_args()
    {"dropbox": dropbox, "gdrive": gdrive}[args.service](args)


if __name__ == "__main__":
    main()
