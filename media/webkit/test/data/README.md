`init.mp4` and `seg0.m4s`: the first 6 seconds of "Tears of Steel" (clear
fMP4, 1280×720 H.264), from Axinom's public test vectors
(https://github.com/Axinom/public-test-vectors).

"Tears of Steel" (c) Blender Foundation | mango.blender.org, licensed under
Creative Commons Attribution 3.0 (https://creativecommons.org/licenses/by/3.0/).

`hls.m3u8` plays the same two files as HLS (`hls.html`).

`hls_multi.m3u8` adds two audio renditions, "English" and "Italiano"
(`hls_audio_en.m3u8`, `hls_audio_it.m3u8`), both six seconds of silent AAC
(`audio_init.mp4`, `audio0.m4s`, made with ffmpeg's `anullsrc`).

`eac3_init.mp4` and `eac3_seg0.m4s`: four seconds of silent 5.1 E-AC-3 (Dolby
Digital Plus) in fragmented MP4, made with ffmpeg's `anullsrc` and `eac3`
encoder.
