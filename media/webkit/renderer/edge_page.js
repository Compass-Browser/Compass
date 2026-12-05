// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Pages that present as Edge on Windows (docs/design/present-as-edge.md,
// "MSMediaKeys"): Edge's legacy, prefixed EME object, window.MSMediaKeys,
// with the two static methods players ask before they pick PlayReady. Runs
// in the main world at document start, before the page's scripts.
//
// Netflix's Edge profile asks only MSMediaKeys which key systems to use:
// without it, it asks for Widevine alone, which Compass's Widevine (no VMP)
// can't play: D7701-1003. It never constructs MSMediaKeys, so only the statics are
// here:
//   MSMediaKeys.isTypeSupported(keySystem, type) -> boolean
//   MSMediaKeys.isTypeSupportedWithFeatures(keySystem, typeWithFeatures)
//       -> "probably" or ""
// typeWithFeatures is Media Foundation's IsTypeSupportedEx query, e.g.
//   video/mp4;codecs="hvc1,mp4a";features="decode-res-x=3840,...,hdr=1"
//
// Both are synchronous, and the browser's answers aren't: at document start
// this script asks requestMediaKeySystemAccess what each PlayReady level
// (SL3000 hardware, SL2000 software) plays, and answers from that. Until
// those answers come back it assumes H.264 at both levels and HEVC in
// hardware. Erring towards yes is safe: Netflix asks while its player starts,
// and a "no" then locks the page into Widevine, while a wrong "yes" only
// costs a real requestMediaKeySystemAccess for that level, which fails, and
// the player tries the next one.
//
// One query is answered for what it's for, not what it asks: Netflix's
// hardware DRM gate, which wants HEVC HDR at 1080p (or a 1440p screen, or an
// HDR display) before it takes PlayReady at all. Its type string has its
// codecs unquoted, a form only that check uses:
//   video/mp4;codecs=hev1.1.6.L93.B0;features=...,hdr=1
// On an SDR screen under 1440p the truthful "" sends Netflix to Widevine,
// which fails (D7701-1003); its only other way in to PlayReady is the Atmos
// endpoint query, whose string also turns on Dolby audio Compass can't play.
// So the gate gets "probably" when hardware PlayReady plays HEVC; every
// stream query (quoted codecs) stays truthful, and SDR screens get SDR.
//
// HDCP (features "hdcp=1" or "hdcp=2") is the policy check of a real
// MediaKeys: "maybe" until it answers (Netflix asks again while it gets
// "maybe"), then "probably" when the output is usable and "" when not.
(() => {
  'use strict';
  if ('MSMediaKeys' in window || !navigator.requestMediaKeySystemAccess) {
    return;
  }

  const HW = 'com.microsoft.playready.recommendation.3000';
  const SW = 'com.microsoft.playready.recommendation.2000';
  const PROBES = {
    avc: 'video/mp4; codecs="avc1.640028"',
    hevc: 'video/mp4; codecs="hvc1.1.6.L120.90"',
    hevc10: 'video/mp4; codecs="hvc1.2.4.L153.90"',
    av1: 'video/mp4; codecs="av01.0.08M.10"',
    vp9: 'video/mp4; codecs="vp09.00.40.08"',
  };

  // What each level plays: codec name -> true. Until the probes finish,
  // H.264 at both and HEVC in hardware (see above).
  const levels = {hw: {avc: true, hevc: true}, sw: {avc: true}};
  // HDCP version asked for -> 'usable', another key status, or 'pending'.
  const hdcp = {};
  let hdrDisplay = false;
  let ec3 = false;

  const requestAccess =
      navigator.requestMediaKeySystemAccess.bind(navigator);
  function probe(keySystem, contentType) {
    return requestAccess(keySystem, [{
             initDataTypes: ['cenc'],
             videoCapabilities: [{contentType}],
             sessionTypes: ['temporary'],
           }])
        .then(() => true, () => false);
  }
  function probeLevel(keySystem, level) {
    const found = {};
    return Promise
        .all(Object.keys(PROBES).map(
            (codec) => probe(keySystem, PROBES[codec]).then((ok) => {
              if (ok) {
                found[codec] = true;
              }
            })))
        .then(() => {
          levels[level] = found;
        });
  }
  try {
    probeLevel(HW, 'hw');
    probeLevel(SW, 'sw');
  } catch (e) {}
  try {
    hdrDisplay = matchMedia('(dynamic-range: high)').matches;
    matchMedia('(dynamic-range: high)').addEventListener('change', (e) => {
      hdrDisplay = e.matches;
    });
  } catch (e) {}
  try {
    ec3 = !!(window.MediaSource &&
             (MediaSource.isTypeSupported('audio/mp4; codecs="ec-3"')));
  } catch (e) {}

  // The HDCP policy check: "1" -> HDCP 1.0, "2" -> HDCP 2.2.
  function hdcpStatus(version) {
    if (!(version in hdcp)) {
      hdcp[version] = 'pending';
      const policy = {minHdcpVersion: version === '1' ? '1.0' : '2.2'};
      const config = [{
        initDataTypes: ['cenc'],
        videoCapabilities: [{contentType: PROBES.avc}],
        sessionTypes: ['temporary'],
      }];
      requestAccess(HW, config)
          .catch(() => requestAccess(SW, config))
          .then((access) => access.createMediaKeys())
          .then((keys) => keys.getStatusForPolicy(policy))
          .then((status) => {
            hdcp[version] = status;
          }, () => {
            // No policy check (no CDM, or no getStatusForPolicy): let
            // Windows enforce HDCP at playback, as it does anyway.
            hdcp[version] = 'usable';
          });
    }
    return hdcp[version];
  }

  // The levels a key system string may use, best first.
  function levelsFor(keySystem) {
    switch (String(keySystem).toLowerCase()) {
      case HW:
      case 'com.microsoft.playready.hardware':
        return ['hw'];
      case SW:
      case 'com.microsoft.playready.software':
        return ['sw'];
      case 'com.microsoft.playready':
      case 'com.microsoft.playready.recommendation':
        return ['sw', 'hw'];
      default:
        return [];
    }
  }

  // 'video/mp4;codecs="hvc1,mp4a";features="a=1,b=2"' ->
  //   {mime, codecs: ['hvc1', 'mp4a'], features: {a: '1', b: '2'}}
  function parse(type) {
    const parts = String(type).split(';');
    const result = {mime: parts[0].trim().toLowerCase(), codecs: [],
                    features: {}};
    for (const part of parts.slice(1)) {
      const eq = part.indexOf('=');
      if (eq < 0) {
        continue;
      }
      const name = part.slice(0, eq).trim().toLowerCase();
      const value = part.slice(eq + 1).trim().replace(/^"|"$/g, '');
      if (name === 'codecs') {
        result.codecs =
            value.split(',').map((c) => c.trim()).filter((c) => c);
      } else if (name === 'features') {
        for (const feature of value.split(',')) {
          const featureEq = feature.indexOf('=');
          if (featureEq > 0) {
            result.features[feature.slice(0, featureEq).trim().toLowerCase()] =
                feature.slice(featureEq + 1).trim();
          }
        }
      }
    }
    return result;
  }

  // The codec name in `levels` a codec string needs, '' when it's audio
  // that every level plays, or null when no level does.
  function codecNeed(codec) {
    const c = codec.toLowerCase();
    if (/^(avc1|avc3)\b/.test(c)) {
      return 'avc';
    }
    if (/^(hvc1|hev1)\b/.test(c)) {
      // Profile 2 is Main 10: "hvc1.2.4.L153.B0".
      return /^(hvc1|hev1)\.2\./.test(c) ? 'hevc10' : 'hevc';
    }
    if (/^av01\b/.test(c)) {
      return 'av1';
    }
    if (/^(vp09|vp9)\b/.test(c)) {
      return 'vp9';
    }
    if (/^(mp4a|opus|flac)\b/.test(c)) {
      return '';
    }
    if (/^(ec-3|ac-3)\b/.test(c)) {
      return ec3 ? '' : null;
    }
    // Dolby Vision and anything else.
    return null;
  }

  function supportedAt(level, query) {
    const plays = levels[level];
    if (query.mime && !/^(video|audio)\/mp4$/.test(query.mime)) {
      return false;
    }
    for (const codec of query.codecs) {
      const need = codecNeed(codec);
      if (need === null || (need && !plays[need])) {
        return false;
      }
    }
    const f = query.features;
    if (f['hdr'] === '1') {
      if (!hdrDisplay || !(plays.hevc10 || plays.av1)) {
        return false;
      }
    }
    // Dolby Vision profiles, and Atmos audio without E-AC-3.
    if (f['ext-profile']) {
      return false;
    }
    if (f['audio-endpoint-codec'] &&
        !(/^dd\+/i.test(f['audio-endpoint-codec']) && ec3)) {
      return false;
    }
    // 4K and up only in hardware.
    const width = Number(f['decode-res-x'] || 0);
    const height = Number(f['decode-res-y'] || 0);
    if (level === 'sw' && (width > 1920 || height > 1080)) {
      return false;
    }
    // encryption-type, display-*: every level has them.
    return true;
  }

  // Netflix's hardware DRM gate (see above): unquoted HEVC codecs, HDR.
  const HW_GATE = /;codecs=(hev1|hvc1)\.[^";]*;features=[^"]*\bhdr=1\b/i;

  // 'probably', 'maybe' (HDCP not known yet) or ''.
  function answer(keySystem, type) {
    if (HW_GATE.test(String(type)) && levelsFor(keySystem).includes('hw') &&
        levels.hw.hevc) {
      return 'probably';
    }
    const query = parse(type === undefined ? '' : type);
    if (!levelsFor(keySystem).some((level) => supportedAt(level, query))) {
      return '';
    }
    const version = query.features['hdcp'];
    if (version === '1' || version === '2') {
      const status = hdcpStatus(version);
      return status === 'pending' ? 'maybe' :
                                    (status === 'usable' ? 'probably' : '');
    }
    return 'probably';
  }

  function MSMediaKeys() {
    throw new TypeError('Illegal constructor');
  }
  Object.defineProperties(MSMediaKeys, {
    isTypeSupported: {
      configurable: true,
      writable: true,
      value: function isTypeSupported(keySystem, type) {
        return answer(keySystem, type) !== '';
      },
    },
    isTypeSupportedWithFeatures: {
      configurable: true,
      writable: true,
      value: function isTypeSupportedWithFeatures(keySystem, type) {
        return answer(keySystem, type);
      },
    },
  });
  Object.defineProperty(window, 'MSMediaKeys', {
    configurable: true,
    writable: true,
    value: MSMediaKeys,
  });
})();
