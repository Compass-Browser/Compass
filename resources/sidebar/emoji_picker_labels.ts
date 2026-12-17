// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Compass UI's emoji picker's words, in the browser's language. The emoji's
// names and keywords stay English (docs/design/spaces.md, "Space icons").

import type {EmojiPickerLabels} from '/compass_ui/emoji_picker.js';

import {i18n} from './i18n.js';

export function emojiPickerLabels(): EmojiPickerLabels {
  return {
    search: i18n('emojiPickerSearch'),
    groups: i18n('emojiPickerCategories'),
    grid: i18n('spaceEditorEmoji'),
    noResults: i18n('emojiPickerNoResults'),
    groupNames: {
      smileys: i18n('emojiPickerGroupSmileys'),
      people: i18n('emojiPickerGroupPeople'),
      nature: i18n('emojiPickerGroupNature'),
      food: i18n('emojiPickerGroupFood'),
      travel: i18n('emojiPickerGroupTravel'),
      activities: i18n('emojiPickerGroupActivities'),
      objects: i18n('emojiPickerGroupObjects'),
      symbols: i18n('emojiPickerGroupSymbols'),
      flags: i18n('emojiPickerGroupFlags'),
    },
  };
}
