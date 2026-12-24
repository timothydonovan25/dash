# Dash ↔ phone BLE link, protocols 2 and 3 (December 2026)

The rules both ends follow on the "Dash Media" link, written so that the
phone app (`backpack`) can implement its half from this page alone. The
message formats themselves are in `radio-and-updates.md` §11.1 and
§11.1.2; this page adds **how much, when and in what order** to send, and
the two new Ctrl lines of protocol 2 (`V`, `A`), and JPEG covers (protocol 3, §5.1).

**Goal, in order:** the link stays up; a button press or a new title gets
across at once, whatever else is in flight; nothing is sent that the other
end already has.

Keywords: **must** is required for protocol 2; **should** is strongly
advised; a v1 phone (no change) still works with a v2 dash.

---

## 1. Why (what went wrong to 2.35)

1. **The dash asked for a 100–200 ms connection interval.** One write
   event every 100–200 ms. A cover is 120 writes: several seconds of link
   time, during which titles and button presses waited.
2. **No LE Data Length Extension.** A 246-byte cover chunk went as ten
   27-byte link-layer packets.
3. **The phone queued a whole cover in Android's stack at once.** Once
   handed to Android, writes cannot be reordered or cancelled. A skip put
   the new title behind up to 120 chunks of a cover nobody wanted.
4. **Covers were pushed for every album change,** including the albums the
   rider skipped straight past.
5. **The dash's watch search scanned half the radio time, forever,** while
   Watch HR was on and no watch answered, taking that time from the phone.
6. **A Ctrl notify that failed was lost** (`F`, `W` flags were marked sent
   anyway).

## 2. The connection

**The dash (done, 2.35.x):**
- Asks once per link for a **30–50 ms interval, slave latency 0,
  supervision timeout 4 s** (`core/ble/link.hpp`). It never asks again.
- Asks for **LE Data Length 251 bytes** (2120 µs).
- Stays on the **1M PHY**: its antenna is weak, and 2M costs about 3 dB.
- Logs what was settled: `phone link: <ms> interval ...` and `MTU <n>`.

**The phone must:**
- Call `requestMtu(256)` once per link, right after connecting, and send
  nothing on Feed or Cover until `onMtuChanged` (or a 2 s timeout).
- Leave the connection priority at **BALANCED** normally.
- Not call `setPreferredPhy`.

**The phone may** call `requestConnectionPriority(HIGH)` when it starts a
cover and `BALANCED` when the cover is done or cancelled. At most one HIGH
per cover, never for anything else, and never more often than once every
5 s (each change is a link-layer procedure that stalls the link briefly).

## 3. One operation at a time, from the app's own queue

Android allows **one outstanding GATT operation per `BluetoothGatt`**.
Anything given to Android is past cancelling. So:

- The app **must** keep its own outgoing queue and hand Android **one write
  at a time**, the next only after `onCharacteristicWrite` for the last
  (write-without-response still calls it back when the stack has taken it).
- On each callback the app takes the **highest-priority** item from its
  queue (§4), oldest first within a priority.
- A write that Android refuses (`writeCharacteristic` returns false or a
  busy status) is retried after 20 ms, the same item, up to 10 times, then
  dropped. A P0 item is never dropped while the link is up.
- On disconnect the queue is **emptied**. The next link starts with a
  snapshot (§7), not a replay.

Feed and Cover writes are **write without response**
(`WRITE_TYPE_NO_RESPONSE`), as today.

## 4. Priorities, phone to dash

| Prio | What | Feed tags |
|---|---|---|
| **P0** | the rider's hands and safety | `B` (pod press), `K` (SOS answer) |
| **P1** | what the rider reads now | `T`, `A`, `L`, `S`, `D`, `P`, `N`, `G`, `W`, `I` |
| **P2** | background | `Y`, `Q`, `U`, `H` |
| **P3** | bulk | Cover chunks |

A P3 chunk is only handed to Android when nothing of P0–P2 is queued.
Since only one write is ever in Android's hands, a new title waits for at
most one chunk (about one connection event).

## 5. Covers: pulled, not pushed (protocol 2)

The dash says which cover it wants on **Ctrl**:

```
A 00a1b2c3     send the cover whose key is 0x00a1b2c3
A 00000000     send no cover; stop the one in progress
```

The key is the same FNV-1a 32 of the album exactly as sent in `L`
(`radio-and-updates.md` §11.1.2), as 8 lower-case hex digits.

**The dash** (`core::ble::CoverAsk`):
- sends `A 00000000` **the moment the album changes** while it has asked
  for a cover;
- sends `A <key>` on the pass after the album changes (2.37.5; it waited 700 ms to 2.37.3, 200 ms in 2.37.4), and only if it does
  not already hold that cover. Skipping through tracks asks for nothing;
- if the cover has not arrived 4 s after asking, asks once more, then
  stops;
- still drops any chunk whose key is not the current album, on arrival
  (`core/media/cover.hpp`), whatever the phone sends.

**A protocol 2 phone must:**
1. Send **no** cover until an `A` names a key, and only if that key matches
   its current album (else ignore the `A`).
2. On `A` with another key, or `A 00000000`: **remove every queued chunk**
   of any other key from its own queue at once. The chunk already in
   Android's hands goes; nothing after it.
3. Send the asked cover from offset 0, 240 pixel bytes a write (361
   writes), in order, as P3. Never interleave two covers.
4. Have sent `L` for that album **before** the first chunk. The dash keys
   the cover on it.
5. On a repeat `A` for the same key, while that cover is still being sent:
   carry on, do not restart. Once it has finished: send it again from 0.

**A v1 phone** (no `V 2` seen) keeps pushing covers as today; the dash
filters the stale ones. It should still do 2. and 4. above.

### 5.1 JPEG covers (protocol 3)

A dash that sends **`V 3`** decodes covers sent as JPEG, in the P4's
hardware JPEG decoder. It still takes raw covers. A dash that sends `V 2`
takes raw covers only: its decoder did not start, or it is older.

Why: a raw cover is 86,528 bytes, 361 writes. A JPEG cover is about
4–8 KB, 17–33 writes. The BLE air time is what limits a cover, not the
dash's link to its radio chip (SDIO, 4-bit at 40 MHz, about 20 MB/s).

**The picture the phone sends:**
- baseline JPEG (SOF0), 8-bit, Huffman. **Not progressive, no
  arithmetic coding, no restart markers.**
- exactly **120 × 120** pixels, already cut to the square tile.
- colour YCbCr 4:4:4, 4:2:2 or 4:2:0, or grayscale. 4:4:4 is best if the
  encoder lets you choose; Android's `Bitmap.compress` gives 4:2:0, which is
  accepted.
- at most **16,384 bytes**. Start at quality 80. If the file is over
  12,000 bytes, encode again at 70, then 60.
- no EXIF or other APPn segments if the encoder can leave them out. They
  only cost writes.

**The chunk (one Cover write):**

```
key   u32 LE   the album's key, as for raw
off   u16 LE   bit 15 SET = JPEG; bits 0..14 = byte offset in the file
len   u16 LE   the whole file's size in bytes (same in every chunk)
data  ...      up to 244 bytes of the file
```

- 8 bytes of header + 244 bytes of data = 252 bytes, which fits the
  253-byte payload of MTU 256.
- Chunks go in order from offset 0, as for raw. The cover is whole when
  `off + data length == len`.
- A raw chunk has bit 15 of `off` clear and no `len` field. Its `off`
  counts 4-byte units (2.37.1), so it never reaches 0x8000 (at most 21,600).
- Never mix raw and JPEG chunks in one cover.

**Fallback:** a JPEG the dash cannot decode is dropped, so the dash asks
for the same key again 4 s later (§5). **If an `A` names a key the phone
already finished sending as JPEG, send that cover raw the next time.**
Then a picture that the decoder refuses still arrives.

**Writes per cover:**

| Cover | Bytes | Writes |
|---|---|---|
| raw RGB565, 208×208 | 86,528 | 361 |
| JPEG, 208×208 (measured 2026-12-21) | about 10,000 | about 42 |
| JPEG at the 16 KB limit | 16,384 | 68 |

### 5.2 Lyric sheets (protocol 4, dash 2.38)

A dash that says `V 4` also takes the track's whole timed lyrics, so it picks
the line due from its own song position: a pause holds the line, a seek or
skip moves it at the next `P`. Two Feed lines (`core/media/lyrics.hpp`):

```
R <key> <count> [1]        a sheet of <count> lines follows; 0: this track has none;
                           1: the .lrc marks its own silences (2.38.4)
E <key> <i> <ms> <text>    line i (0, 1, ... in order), at <ms> of song time
```

- `key`: 8 hex digits, FNV-1a 32 of the title, a 0x1F byte, then the album,
  each exactly as `T` and `L` carry them (cut to 59 bytes, trimmed). The dash
  shows a sheet only under the title and album it was keyed on.
- `ms` decimal, the phone's lyric offset already applied; `text` a field as
  any other (59 bytes at most), absent for an instrumental gap.
- At most 160 lines; the phone cuts there.
- Blank lines: with flag 1 they are the file's own, and the dash clears the
  lyrics at one at once. Without it the phone estimated them (backpack
  `LyricSheet.withGapMarkers`, only for a file with none), and the dash
  holds the last line sung 5 s past one.
- Sent after the Feed lines and any cover, a line a write, like a cover's
  chunks (backpack `LinkQueue`). A new track's sheet replaces one not yet
  sent; each new link sends the current one again (the dash may have
  restarted). A line out of order drops that sheet until the next `R`.
- The dash files both lines on the NimBLE host task, never through `ble`'s
  16-line queue, so a burst loses nothing.
- Keep sending `Y`: a dash before 2.38 shows only that, and 2.38 falls back
  to it for a track with no sheet.

### 5.3 Cover previews (protocol 5, dash 2.38.6)

A dash that says `V 5` takes a preview of the cover first: the same picture
at 16×16 as raw RGB565, 512 bytes, 3 writes. Its chunks have a JPEG chunk's
header (§5.1) with bit 14 of `off` set as well (`0xC000 | byte offset`) and
`len` 512. Raw, not JPEG: the P4's decoder timed out (0x107) on a 32 px
JPEG from the phone, while a 208 px one decodes in 3 ms. The phone sends
them straight before the full JPEG, as one cover (backpack
`CoverSet.previewed`), only when the full one goes as JPEG.

The dash gathers it apart from the cover into its own two-buffer slot, not
the cache. MEDIA draws it scaled up to 208 px, the loading bar over it,
until the full cover replaces it.

## 6. Send only what changed

Per link, the phone **must** remember the last value it sent for each of
`T A L S D H` and **not** send a line equal to it. Also:

- **`P`** (position anchor) only on a track change, a seek, play/pause, or
  when the phone's position and the dash's extrapolation would differ by
  more than 1 s (check once every 30 s). Never periodically for its own
  sake: the dash runs the clock.
- **`Y`** (lyric) only when the line changes.
- **Coalescing in the queue:** a new `T`, `A`, `L`, `S`, `D`, `P`, `Y`,
  `Q`, `U`, `H`, `O` or `I` **replaces** a queued, not yet sent line with the same
  tag. Rapid skips then send only the last track's lines. `B`, `K`, `N`,
  `G` and `W` are events and are never merged.
- **On a track change**, queue in this order: `T`, then `A` and `L` if they
  changed, `D`, `S`, `P`. `T` resets the position on the dash.
- `U` at each link and every 5 min; `H` on a change; `Q` at 1 Hz only while
  the dash's last `F` was `F 1`.

## 7. A new link

After encryption, the Ctrl subscription and the MTU exchange:

1. The phone sends `U`, `H`, then a snapshot of the current track: `T`,
   `A`, `L`, `S`, `D`, `P` (each once), then `Y` if any.
2. The dash sends `V 2` (§8) and its current `F`, and from then `A` lines.
3. A v1 phone reads the Cover characteristic and pushes a cover if the
   dash's key differs. A v2 phone waits for `A`.

## 8. Ctrl, dash to phone

| Line | Meaning | Since |
|---|---|---|
| `C 0` / `C 1` / `C 2` | previous / play-pause / next | 1.x |
| `X <id> <lat> <lon> <age_s>` | crash SOS | 2.x |
| `X <id> ok` | the rider is OK | 2.24 |
| `F 1` / `F 0` | send / stop the phone's GPS (`Q`) | 2.33 |
| `W <password>` | the hotspot is up | 2.34 |
| `R ...` | ride summary | 2.34 |
| **`V 2`** / **`V 3`** | protocol version, once per link; 3 = JPEG covers (§5.1) | **2.35.x** / **2.36** |
| **`A <key8>`** | the cover wanted, `00000000` none (§5) | **2.35.x** |

- The phone **must ignore** a Ctrl line it does not know.
- A phone that sees `V 2` (or higher) follows §5; without it, v1.
- A phone that sees `V 3` (or higher) may send JPEG covers (§5.1).
- The dash queues Ctrl lines (`core::ble::Outbox`): `C` and `X` first, then
  `F`, `W`, `V`, `A`, then `R`. A notify that fails is retried on the next
  50 ms pass. At most 4 lines a pass. A queued `F`, `W`, `V`, `A` or `R` is
  replaced by a newer one of its tag before it goes, so the phone may not
  see every intermediate value; the last one is always the truth.

## 9. Targets

With the above, on a 30–50 ms link with DLE:

| Event | Budget |
|---|---|
| Pod press on the phone (`B`) to the dash | under 100 ms |
| Track skip to the new title on the dash, even mid-cover | under 150 ms |
| Cover after the rider stops skipping | about 0.5 s to send (a 208 px JPEG); no settle |

## 10. Checklist for the phone app

- [ ] `requestMtu(256)` once per link; wait for it.
- [ ] Own queue, one GATT op in flight, priorities P0–P3, oldest first.
- [ ] Coalesce same-tag lines in the queue (§6), never `B K N G W`.
- [ ] Remember the last sent value per tag; skip repeats.
- [ ] `P` only on track change, seek, state change or real drift.
- [ ] Parse Ctrl `V` and `A`; ignore unknown Ctrl lines.
- [ ] v2: covers only on `A <key>` matching the current album; purge other
      keys' chunks on any `A`.
- [ ] v3: send covers as 208x208 baseline JPEG (a side the P4 decoder takes: a multiple of 8), at most 16 KB (§5.1); on a
      repeat `A` for a key already sent as JPEG, send it raw.
- [ ] Optional: HIGH priority only for the length of one cover.
- [ ] Empty the queue on disconnect; snapshot on the next link (§7).
