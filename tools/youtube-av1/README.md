# YouTube: prefer AV1 (Edge / Chrome)

With kernel 0.1.91+ and the VideoToolbox plug-in (`video/vtav1`), AV1 video is decoded by the card's VCN.
The script is optional. Without it YouTube picks the format itself and the card decodes both: Edge 158 with an empty profile got
AV1 up to 1080p and VP9 at 1440p (10 Dec 2026). The script only makes YouTube send these browsers AV1 at the larger sizes too
(smaller streams at the same quality) when a video has it.
Live streams are decoded on the card without it as well: in that check two YouTube live streams came as AV1 up to 1080p and as
VP9 at 1440p.

`youtube-prefer-av1.user.js` does two things on youtube.com before the player starts:

- it answers Media Capabilities queries for VP9 with `smooth: false, powerEfficient: false` (VP9 stays *supported*, so
  videos without an AV1 version still play VP9), so YouTube picks AV1 when a video has it;
- it sets YouTube's own "AV1 settings: Always prefer AV1" choice (`localStorage yt-player-av1-pref = 8192`), which the
  settings page does not show on every account.

## Safari

Nothing to do, and the script is not needed there: Safari picks AV1 by itself, and with the installer's system-volume step
(`authenticated-root` disabled) it decodes AV1, VP9 (YouTube live included) and H.264 / HEVC on the card.
Version 2.2-n48 hid VP9 from Safari on live streams (so YouTube sent H.264); 2.3-n48 drops that again, because Safari now decodes
VP9 on the card (plug-in 0.2.1).

## Edge / Chrome

1. Install the Tampermonkey extension ([Edge Add-ons](https://microsoftedge.microsoft.com/addons/detail/tampermonkey/iikmkjmpaadaobahmlepeloendndfphd) /
   [Chrome Web Store](https://chromewebstore.google.com/detail/tampermonkey/dhdgffkkebhmkfjojejmpbldmpobfkfo); Brave and Opera use the Chrome one).
2. Extension settings (edge://extensions or chrome://extensions) -> Tampermonkey -> Details -> turn on **Allow user scripts**
   (newer Chromium versions run no user script without it).
3. Open [youtube-prefer-av1.user.js](https://raw.githubusercontent.com/ekremx25/9070XT-9060XT-Hackintosh-macOS/main/tools/youtube-av1/youtube-prefer-av1.user.js)
   and click **Install** in Tampermonkey (or: Tampermonkey -> Create a new script -> replace the text with the file's -> Save).
4. Reload YouTube. Check with right-click on the video -> "Stats for nerds": the codec line shows `av01`.

To undo: disable or delete the script in Tampermonkey (and pick "Auto" again in YouTube's Settings -> Playback -> AV1 settings).

## Credit

Written by DrogaBox and Izzy, MIT License, from [vcn-video-decoders](https://github.com/wh0ami7/vcn-video-decoders)
(`userscript/youtube-prefer-av1.user.js`); this copy adds the YouTube AV1 setting. Licence text:
`LICENSES/vcn-video-decoders-MIT-LICENSE.txt`.
