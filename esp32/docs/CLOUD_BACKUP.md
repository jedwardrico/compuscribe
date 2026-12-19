# Cloud backup (ESP32)

Press **Ctrl+E** to copy your saved documents to a cloud folder. The ESP32 can't run
rclone like the Pi version, so it talks **WebDAV** directly over HTTPS. That covers
Nextcloud, ownCloud, Synology/QNAP, Box, pCloud, Fastmail, and anything else with a
WebDAV address. **Google Drive and Dropbox have no WebDAV**, so they can't be used
directly (use a WebDAV service, or sync a Nextcloud folder to them).

- One-way copy. New and changed `.md` files in `/documents` are uploaded; nothing is
  ever deleted or overwritten with older data. Deleting a file on the board does
  **not** delete its backup.
- The open document is saved first. Text that has never been saved (no file name yet)
  is not uploaded: press Ctrl+S first.
- Changes are found by content, not file dates (the board has no real clock). The
  board remembers a fingerprint of each uploaded file in `/cloud_synced.txt`. If you
  `uploadfs`, that is erased too, so everything is simply uploaded again.
- It turns Wi-Fi on only when something needs uploading (typically 3-10 s), then off.
  **Typing pauses while it runs**; keys pressed meanwhile are handled afterwards.
- The corner of the screen shows `[Syncing]`, then `[Synced]`, or `[Offline]`,
  `[Partial]` (some files failed; they are retried next time), `[Failed]` or
  `[Setup?]` (no `cloud_url` or Wi-Fi in `config.txt`). The reason is printed on the
  serial monitor (`pio device monitor`).

## Setup

1. Create an **app password** for the typewriter in your WebDAV service (Nextcloud:
   Settings > Security > Devices & sessions). Don't use your main password: it is
   stored as plain text on the board.
2. Find your WebDAV address. For Nextcloud it is
   `https://HOST/remote.php/dav/files/USERNAME/` (Settings > Files shows it).
   Add a folder name, e.g. `.../PiQuill`. The folder is created if missing, but its
   parent must exist.
3. Add to `data/config.txt` (see `config.example.txt`; Wi-Fi settings are needed too):

   ```
   cloud_url=https://cloud.example.com/remote.php/dav/files/me/PiQuill
   cloud_user=me
   cloud_password=the-app-password
   ```

4. `pio run -e typing -t uploadfs` (this erases saved documents on the board, so do it
   before you start writing), then `pio run -e typing -t upload`.
5. Write something, Ctrl+S, Ctrl+E.

`http://` addresses work (a server on your home network) but send the password
unencrypted. `https://` servers are checked against the root certificates built into
the firmware, so a self-signed certificate is refused.

## Not done

- Automatic backup (on idle or at power-down). Wi-Fi time at boot already exists, so
  this would be a small addition.
- Running the upload in the background while you keep typing.
- Not tested on the board yet: the WebDAV upload (`cloud_webdav.cpp`) is written
  against the Arduino-ESP32 3.x API but has not been compiled or run on hardware.
  The selection logic (`cloud_sync.cpp`) is tested on a PC with a fake uploader.
