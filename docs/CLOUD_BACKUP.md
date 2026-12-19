# Cloud backup (ESP32)

Press **Ctrl+E** to copy your saved documents to the cloud. The ESP32 can't run
rclone like the Pi version, so it talks to the services directly. Pick one:

| `cloud_provider` | Service | Sign-in |
|---|---|---|
| `dropbox` | Dropbox | one-time browser sign-in on a PC (`tools/cloud_auth.py`) |
| `gdrive` | Google Drive | one-time browser sign-in on a PC (`tools/cloud_auth.py`) |
| `webdav` | Nextcloud, ownCloud, Synology, Box, pCloud, ... | user name + app password |

How it behaves (all three):

- One-way copy. New and changed `.md` files in `/documents` are uploaded, replacing the
  same-named file in the cloud. Nothing is ever deleted: deleting a file on the board
  does **not** delete its backup.
- The open document is saved first. Text that has never been saved (no file name yet)
  is not uploaded: press Ctrl+S first.
- Changes are found by content, not file dates (the board has no real clock). The
  board remembers a fingerprint of each uploaded file in `/cloud_synced.txt`. If you
  `uploadfs`, that is erased too, so everything is simply uploaded again.
- Wi-Fi is turned on only when something needs uploading (typically 3-10 s), then off.
  **Typing pauses while it runs**; keys pressed meanwhile are handled afterwards.
- The corner of the screen shows `[Syncing]`, then `[Synced]`, or `[Offline]`
  (couldn't connect or sign in), `[Partial]` (some files failed; they are retried next
  time), `[Failed]` or `[Setup?]` (not set up in `config.txt`). The reason is printed
  on the serial monitor (`pio device monitor`).
- Everything goes over HTTPS, checked against the root certificates built into the
  firmware. Credentials are stored as plain text in `/config.txt` on the board's flash,
  so use accounts/apps with limited access, as below.

All settings go in `data/config.txt` (copy `config.example.txt`; the Wi-Fi settings are
needed too), then `pio run -e typing -t uploadfs`. **That erases saved documents on the
board**, so do it before you start writing, or copy your documents off first.

## Dropbox

1. Go to <https://www.dropbox.com/developers/apps>, **Create app**: *Scoped access*,
   *App folder*, any name. On its **Permissions** tab tick `files.content.write` and
   press Submit. (With an App folder, files land in `Dropbox/Apps/<your app name>/`.)
2. Copy the **App key** from the Settings tab.
3. On a computer with a browser:

   ```
   python3 tools/cloud_auth.py dropbox --client-id YOUR_APP_KEY
   ```

   Allow access, paste the code it shows, and it prints the lines to add to `config.txt`:

   ```
   cloud_provider=dropbox
   cloud_client_id=YOUR_APP_KEY
   cloud_refresh_token=...
   cloud_folder=CompuScribe
   ```

The refresh token doesn't expire (unless you revoke the app). No app secret is needed.

## Google Drive

Files are created in a `CompuScribe` folder in My Drive (`cloud_folder` to change it). The
app uses the `drive.file` permission, so it can only see files it created itself, never
the rest of your Drive. That also means a folder or file you create by hand with the
same name is not found, and a new one is made.

1. At <https://console.cloud.google.com/>, create a project, then **APIs & Services >
   Library > Google Drive API > Enable**.
2. **OAuth consent screen**: user type *External*, fill in the app name and your email.
   Then set the publishing status to **In production**. While it says *Testing*, Google
   expires the token after 7 days. `drive.file` is not a sensitive scope, so no
   verification is needed (users just see an "unverified app" warning once, which is
   you).
3. **Credentials > Create credentials > OAuth client ID**, type *Desktop app*. Copy the
   client ID and secret (for desktop apps Google doesn't treat the secret as confidential).
4. On a computer with a browser:

   ```
   python3 tools/cloud_auth.py gdrive --client-id ID --client-secret SECRET
   ```

   Sign in, allow access, and it prints:

   ```
   cloud_provider=gdrive
   cloud_client_id=...
   cloud_client_secret=...
   cloud_refresh_token=...
   ```

## WebDAV (Nextcloud and others)

1. Create an **app password** for the typewriter (Nextcloud: Settings > Security >
   Devices & sessions). Don't use your main password.
2. Find your WebDAV address. For Nextcloud it is
   `https://HOST/remote.php/dav/files/USERNAME/` (Settings > Files shows it). Add a
   folder name. The folder is created if missing, but its parent must exist.

   ```
   cloud_provider=webdav
   cloud_url=https://cloud.example.com/remote.php/dav/files/me/CompuScribe
   cloud_user=me
   cloud_password=the-app-password
   ```

`http://` addresses work (a server on your home network) but send the password
unencrypted. A self-signed certificate is refused.

## Not done

- Automatic backup (on idle or at power-down). Wi-Fi time at boot already exists, so
  this would be a small addition.
- Running the upload in the background while you keep typing.
- **Not tested on the board or against the real services.** The request sequences are
  checked on a PC against a fake server (`test/cloud_providers_test.cpp`), written from
  each service's API documentation. The HTTPS transport (`cloud_http_esp.cpp`) has not
  been compiled for the ESP32.
