// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

package it.cipi1965.compass.shell

import androidx.annotation.StringRes
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.FlowRow
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.lazy.LazyRow
import androidx.compose.foundation.lazy.grid.GridCells
import androidx.compose.foundation.lazy.grid.GridItemSpan
import androidx.compose.foundation.lazy.grid.LazyVerticalGrid
import androidx.compose.foundation.lazy.grid.items
import androidx.compose.foundation.lazy.grid.rememberLazyGridState
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.text.input.TextFieldLineLimits
import androidx.compose.foundation.text.input.rememberTextFieldState
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.produceState
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.runtime.snapshotFlow
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.heading
import androidx.compose.ui.semantics.selected
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import it.cipi1965.compass.R

/**
 * A space's icon (docs/design/spaces.md, "Space icons"): its emoji, its symbol (one of
 * SpaceSymbols, drawn in |color|), or its name's initial. |size| is the glyph's.
 */
@Composable
internal fun SpaceGlyph(emoji: String, symbol: String, name: String, color: Color, size: Dp = 20.dp) {
    val known = if (emoji.isEmpty()) SpaceSymbols.find(symbol) else null
    when {
        emoji.isNotEmpty() -> Text(emoji, fontSize = size.value.sp)
        known != null -> Sym(known.icon, size.value / 1.2f, color)
        else ->
            Text(
                name.take(1).uppercase().ifEmpty { "•" },
                fontSize = size.value.sp,
                fontWeight = FontWeight.Bold,
                fontFamily = FontFamily.SansSerif,
                color = color,
            )
    }
}

/** The space's icon now: "emoji", "symbol" or "" (none), and its value. */
private fun SidebarState.Space.icon(): Pair<String, String> =
    when {
        emoji.isNotEmpty() -> "emoji" to emoji
        symbol.isNotEmpty() -> "symbol" to symbol
        else -> "" to ""
    }

/**
 * The theme editor's Icon card, as the desktop's space editor: no icon (the initial), the quick
 * glyphs (the first 28, the old symbols), the glyph button (the space's glyph when it isn't a
 * quick one, or a grid), which opens the glyph picker, and the emoji button (the space's emoji,
 * or a smiley), which opens the emoji picker. Picking sets the icon at once.
 */
@Composable
internal fun SpaceIconChooser(space: SidebarState.Space, accent: Color, onPick: (kind: String, value: String) -> Unit) {
    // What was picked shows at once; the space's snapshot follows.
    var picked by remember(space.id) { mutableStateOf(space.icon()) }
    LaunchedEffect(space.emoji, space.symbol) { picked = space.icon() }
    var choosingEmoji by remember { mutableStateOf(false) }
    var choosingGlyph by remember { mutableStateOf(false) }
    val pick = { kind: String, value: String ->
        picked = kind to value
        onPick(kind, value)
    }
    val onTile = MaterialTheme.colorScheme.onSurface
    FlowRow(
        Modifier.fillMaxWidth().padding(12.dp),
        horizontalArrangement = Arrangement.spacedBy(6.dp, Alignment.CenterHorizontally),
        verticalArrangement = Arrangement.spacedBy(6.dp),
    ) {
        IconTile(stringResource(R.string.compass_space_icon_none), picked.first == "", accent, { pick("", "") }) {
            SpaceGlyph("", "", space.name, onTile, 18.dp)
        }
        for (symbol in SpaceGlyphSearch.QUICK) {
            val selected = picked == ("symbol" to symbol.name)
            IconTile(symbol.label, selected, accent, { pick("symbol", symbol.name) }) {
                Sym(symbol.icon, 15f, onTile)
            }
        }
        val glyph = if (picked.first == "symbol") SpaceSymbols.find(picked.second) else null
        val other = glyph?.takeIf { g -> SpaceGlyphSearch.QUICK.none { it.name == g.name } }
        val glyphsLabel = stringResource(R.string.compass_space_glyph_button)
        IconTile(other?.let { "$glyphsLabel, ${it.label}" } ?: glyphsLabel, other != null, accent, { choosingGlyph = true }) {
            Sym(other?.icon ?: R.drawable.compass_space_widget, 15f, onTile)
        }
        val emoji = if (picked.first == "emoji") picked.second else ""
        IconTile(stringResource(R.string.compass_space_icon_emoji), emoji.isNotEmpty(), accent, { choosingEmoji = true }) {
            Text(emoji.ifEmpty { "🙂" }, fontSize = 18.sp)
        }
    }
    EmojiPickerSheet(
        choosingEmoji,
        selected = if (picked.first == "emoji") picked.second else "",
        onPick = {
            pick("emoji", it)
            choosingEmoji = false
        },
        onDismiss = { choosingEmoji = false },
    )
    SpaceGlyphPickerSheet(
        choosingGlyph,
        selected = if (picked.first == "symbol") picked.second else "",
        accent = accent,
        onPick = {
            pick("symbol", it)
            choosingGlyph = false
        },
        onDismiss = { choosingGlyph = false },
    )
}

/**
 * The space glyph picker (docs/design/android.md, "Space icons"): a search field and every glyph
 * of SpaceSymbols in its category's section, or the search's results (SpaceGlyphSearch). The
 * chosen one (|selected|, a name) is marked and scrolled to. Picking calls |onPick| with the name.
 */
@Composable
internal fun SpaceGlyphPickerSheet(
    open: Boolean,
    selected: String,
    accent: Color,
    onPick: (String) -> Unit,
    onDismiss: () -> Unit,
) {
    CompassSheet(open, onDismiss = onDismiss) {
        val search = rememberTextFieldState()
        var query by remember { mutableStateOf("") }
        LaunchedEffect(search) { snapshotFlow { search.text.toString() }.collect { query = it } }
        val sections = remember(query) { SpaceGlyphSearch.sections(query) }
        val grid = rememberLazyGridState()
        LaunchedEffect(query) {
            // The chosen glyph's row when opening; the top for a search.
            var index = 0
            if (query.isBlank() && selected.isNotEmpty()) {
                var i = 0
                for (section in sections) {
                    i++ // The header.
                    val at = section.glyphs.indexOfFirst { it.name == selected }
                    if (at >= 0) {
                        index = i + at
                        break
                    }
                    i += section.glyphs.size
                }
            }
            grid.scrollToItem(index)
        }
        val onTile = MaterialTheme.colorScheme.onSurface
        Column(Modifier.fillMaxWidth().height(480.dp).padding(horizontal = 12.dp)) {
            Text(
                stringResource(R.string.compass_space_glyph_picker_title),
                style = MaterialTheme.typography.titleMedium,
                modifier = Modifier.padding(start = 4.dp, bottom = 8.dp).semantics { heading() },
            )
            OutlinedTextField(
                state = search,
                placeholder = { Text(stringResource(R.string.compass_space_glyph_search)) },
                lineLimits = TextFieldLineLimits.SingleLine,
                modifier = Modifier.fillMaxWidth(),
            )
            if (sections.isEmpty()) {
                Box(Modifier.fillMaxSize(), contentAlignment = Alignment.Center) {
                    Text(
                        stringResource(R.string.compass_space_glyph_no_results),
                        color = MaterialTheme.colorScheme.onSurfaceVariant,
                    )
                }
                return@Column
            }
            LazyVerticalGrid(
                GridCells.Adaptive(46.dp),
                state = grid,
                contentPadding = PaddingValues(top = 4.dp, bottom = 16.dp),
                modifier = Modifier.fillMaxSize(),
            ) {
                for (section in sections) {
                    item(key = "category:" + section.category.id, span = { GridItemSpan(maxLineSpan) }) {
                        Text(
                            section.category.label,
                            style = MaterialTheme.typography.labelLarge,
                            color = MaterialTheme.colorScheme.onSurfaceVariant,
                            modifier = Modifier.padding(start = 4.dp, top = 12.dp, bottom = 4.dp).semantics { heading() },
                        )
                    }
                    items(section.glyphs, key = { it.name }) { glyph ->
                        val isSelected = glyph.name == selected
                        val shape = RoundedCornerShape(10.dp)
                        Box(
                            Modifier.size(46.dp)
                                .clip(shape)
                                .background(if (isSelected) accent.copy(alpha = 0.16f) else Color.Transparent)
                                .border(1.5.dp, if (isSelected) accent else Color.Transparent, shape)
                                .clickable { onPick(glyph.name) }
                                .semantics {
                                    contentDescription = glyph.label
                                    this.selected = isSelected
                                },
                            contentAlignment = Alignment.Center,
                        ) {
                            Sym(glyph.icon, 18f, onTile)
                        }
                    }
                }
            }
        }
    }
}

@Composable
private fun IconTile(label: String, selected: Boolean, accent: Color, onClick: () -> Unit, content: @Composable () -> Unit) {
    val shape = RoundedCornerShape(10.dp)
    Box(
        Modifier.size(44.dp)
            .clip(shape)
            .background(if (selected) accent.copy(alpha = 0.16f) else CompassStyle.fill)
            .border(1.5.dp, if (selected) accent else Color.Transparent, shape)
            .clickable(onClick = onClick)
            .semantics {
                contentDescription = label
                this.selected = selected
            },
        contentAlignment = Alignment.Center,
    ) {
        content()
    }
}

// The groups' names, by the data's ids (the desktop's GROUP_LABELS).
@StringRes
private fun groupLabel(id: String): Int =
    when (id) {
        "smileys" -> R.string.compass_emoji_group_smileys
        "people" -> R.string.compass_emoji_group_people
        "nature" -> R.string.compass_emoji_group_nature
        "food" -> R.string.compass_emoji_group_food
        "travel" -> R.string.compass_emoji_group_travel
        "activities" -> R.string.compass_emoji_group_activities
        "objects" -> R.string.compass_emoji_group_objects
        "symbols" -> R.string.compass_emoji_group_symbols
        else -> R.string.compass_emoji_group_flags
    }

/**
 * The emoji picker (the desktop's <compass-emoji-picker>): a search field, the groups as tabs,
 * and the group's emoji or the search's results (EmojiData.search). An emoji typed with the
 * keyboard's own picker, or pasted, is a result of its own. Picking calls |onPick|.
 */
@Composable
internal fun EmojiPickerSheet(open: Boolean, selected: String, onPick: (String) -> Unit, onDismiss: () -> Unit) {
    CompassSheet(open, onDismiss = onDismiss) {
        val context = LocalContext.current
        val groups by produceState<List<EmojiData.Group>?>(null) { value = EmojiData.groups(context) }
        val search = rememberTextFieldState()
        var query by remember { mutableStateOf("") }
        LaunchedEffect(search) { snapshotFlow { search.text.toString() }.collect { query = it } }
        val all = groups
        // The selected emoji's group first, else the first.
        var groupId by remember(all) {
            mutableStateOf(all?.firstOrNull { g -> g.emoji.any { it.emoji == selected } }?.id ?: all?.firstOrNull()?.id ?: "")
        }
        val grid = rememberLazyGridState()
        LaunchedEffect(query, groupId) { grid.scrollToItem(0) }
        Column(Modifier.fillMaxWidth().height(480.dp).padding(horizontal = 12.dp)) {
            OutlinedTextField(
                state = search,
                placeholder = { Text(stringResource(R.string.compass_emoji_search)) },
                lineLimits = TextFieldLineLimits.SingleLine,
                modifier = Modifier.fillMaxWidth(),
            )
            if (all == null) {
                Box(Modifier.fillMaxSize(), contentAlignment = Alignment.Center) { CircularProgressIndicator() }
                return@Column
            }
            val searching = query.isNotBlank()
            val categories = stringResource(R.string.compass_emoji_categories)
            LazyRow(
                Modifier.fillMaxWidth().padding(vertical = 6.dp).semantics { contentDescription = categories },
                horizontalArrangement = Arrangement.spacedBy(2.dp),
            ) {
                items(all, key = { it.id }) { group ->
                    val current = !searching && group.id == groupId
                    val label = stringResource(groupLabel(group.id))
                    Box(
                        Modifier.size(40.dp)
                            .clip(RoundedCornerShape(10.dp))
                            .background(if (current) CompassStyle.fill else Color.Transparent)
                            .clickable {
                                search.edit { replace(0, length, "") }
                                groupId = group.id
                            }
                            .semantics {
                                contentDescription = label
                                this.selected = current
                            },
                        contentAlignment = Alignment.Center,
                    ) {
                        Text(group.icon, fontSize = 20.sp)
                    }
                }
            }
            val shown =
                if (searching) EmojiData.search(all, query)
                else all.firstOrNull { it.id == groupId }?.emoji.orEmpty()
            if (searching && shown.isEmpty()) {
                Box(Modifier.fillMaxSize(), contentAlignment = Alignment.Center) {
                    Text(
                        stringResource(R.string.compass_emoji_no_results),
                        color = MaterialTheme.colorScheme.onSurfaceVariant,
                    )
                }
                return@Column
            }
            LazyVerticalGrid(
                GridCells.Adaptive(46.dp),
                state = grid,
                contentPadding = PaddingValues(bottom = 16.dp),
                modifier = Modifier.fillMaxSize(),
            ) {
                items(shown, key = { it.emoji }) { emoji ->
                    val isSelected = emoji.emoji == selected
                    Box(
                        Modifier.size(46.dp)
                            .clip(RoundedCornerShape(10.dp))
                            .background(if (isSelected) CompassStyle.fill else Color.Transparent)
                            .clickable { onPick(emoji.emoji) }
                            .semantics {
                                contentDescription = emoji.name
                                this.selected = isSelected
                            },
                        contentAlignment = Alignment.Center,
                    ) {
                        Text(emoji.emoji, fontSize = 26.sp)
                    }
                }
            }
        }
    }
}
