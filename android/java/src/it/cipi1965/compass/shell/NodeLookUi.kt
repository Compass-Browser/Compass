// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

package it.cipi1965.compass.shell

import androidx.compose.foundation.Canvas
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.RowScope
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.aspectRatio
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberUpdatedState
import androidx.compose.runtime.setValue
import androidx.compose.runtime.snapshotFlow
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.draw.drawBehind
import androidx.compose.ui.geometry.CornerRadius
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Rect
import androidx.compose.ui.geometry.RoundRect
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.Path
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.graphics.drawscope.clipRect
import androidx.compose.ui.layout.layout
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.heading
import androidx.compose.ui.semantics.selected
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.LayoutDirection
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.offset
import androidx.compose.ui.unit.sp
import it.cipi1965.compass.R
import it.cipi1965.compass.ui.CardSection
import kotlinx.coroutines.delay

// How the sidebar's folders and dividers look (docs/design/android.md, "Folders and dividers"; the
// desktop's sidebar.md, "Icon and color", "Dividers" and "Folder style"): the rows as the
// folder style (FolderStyle.kt) draws them, a divider's row, and the sheet that sets an icon and a color.

/** What a folder's line or card is drawn in when it has no color. */
private val GREY = Color(0xFF8E9099)

/** "#rrggbb" as a color, or null for none. */
internal val SidebarState.Node.lookColor: Color?
    get() = Rgb.parse(color)?.color

/**
 * The rows of a tree of entries, as the list shows them, with what the folder style draws behind
 * them: the list's items are flat, so each row draws its part of its folders' lines and cards.
 */
internal class TreeRow(
    val node: SidebarState.Node,
    /** The tab tree |node| heads, or null. */
    val tabTree: SidebarState.Node?,
    /** How far in the row's content is, past the row's own padding; the row itself isn't. */
    val indent: Dp,
    /** How far in the row is. */
    val start: Dp,
    val end: Dp,
    /** The cards it's on, the outermost first, and the lines beside it. */
    val cards: List<Card>,
    val lines: List<Line>,
) {
    /** Room above and below the row, inside and between cards. */
    var top = 0.dp
    var bottom = 0.dp

    /** A folder's card, from its own row to its last entry's. */
    class Card(val color: Color, val start: Dp, val end: Dp) {
        lateinit var first: TreeRow
        lateinit var last: TreeRow
        /** Where it ends, under |last|'s content. */
        var below = 0.dp
    }

    /** A folder's guide line, beside its entries; |x|: its middle. */
    class Line(val color: Color, val x: Dp) {
        lateinit var first: TreeRow
        lateinit var last: TreeRow
    }

    companion object {
        /** Room a tab tree's disclosure takes before its head's favicon (TreeDisclosure, and the row's spacing). */
        private val TREE_DISCLOSURE = 28.dp

        /** How far in the entries of a folder with a guide line are. */
        private val LINE_INDENT = 26.dp

        /** The middle of a folder's chevron, from its row's start. */
        private val CHEVRON = 18.6.dp

        /** Under a card's last entry, and beside its entries. */
        private val CARD_PADDING = 5.dp

        /** Above and below a card: 6 between two, with the list's own spacing. */
        private val CARD_MARGIN = 2.dp

        /** The list's space between two rows. */
        val SPACING = 2.dp

        /**
         * A tab tree's entries start at their head's favicon, as an outline's do, so a head's
         * favicon is never right of its tabs'.
         */
        fun of(nodes: List<SidebarState.Node>, style: FolderStyle.Value): List<TreeRow> {
            val rows = ArrayList<TreeRow>()
            fun add(nodes: List<SidebarState.Node>, indent: Dp, start: Dp, end: Dp, cards: List<Card>, lines: List<Line>) {
                for (node in nodes) {
                    if (node.isTabTree) {
                        // A tab tree (docs/design/sidebar.md, "Tree-style tabs"): its head's row,
                        // and the tabs opened from it under it; no folder style.
                        rows += TreeRow(node.children[0], node, indent, start, end, cards, lines)
                        if (!node.collapsed) {
                            add(node.children.drop(1), indent + CompassStyle.indent + TREE_DISCLOSURE, start, end, cards, lines)
                        }
                        continue
                    }
                    // A split's panes share its row (NodeRow).
                    if (!node.isFolder) {
                        rows += TreeRow(node, null, indent, start, end, cards, lines)
                        continue
                    }
                    val children = if (node.collapsed) emptyList() else node.children
                    // A live folder has no look of its own.
                    val color = node.lookColor.takeIf { node.hasLook } ?: GREY
                    val first = rows.size
                    when (style) {
                        FolderStyle.Value.PLAIN -> {
                            rows += TreeRow(node, null, indent, start, end, cards, lines)
                            add(children, indent + CompassStyle.indent, start, end, cards, lines)
                        }
                        FolderStyle.Value.GUIDE_LINE -> {
                            rows += TreeRow(node, null, indent, start, end, cards, lines)
                            if (children.isEmpty()) continue
                            val line = Line(color, start + indent + CHEVRON)
                            add(children, indent, start + LINE_INDENT, end, cards, lines + line)
                            line.first = rows[first + 1]
                            line.last = rows.last()
                        }
                        FolderStyle.Value.CARDS -> {
                            val card = Card(color, start + indent, end)
                            rows += TreeRow(node, null, 0.dp, start + indent, end, cards + card, lines)
                            add(children, 0.dp, start + indent + CompassStyle.indent, end + CARD_PADDING, cards + card, lines)
                            card.first = rows[first]
                            card.last = rows.last()
                            card.first.top += CARD_MARGIN
                            if (children.isNotEmpty()) card.last.bottom += CARD_PADDING
                            card.below = card.last.bottom
                            card.last.bottom += CARD_MARGIN
                        }
                    }
                }
            }
            add(nodes, 0.dp, 0.dp, 0.dp, emptyList(), emptyList())
            return rows
        }
    }
}

/** Draws |row|'s part of its folders' cards and lines, and gives the row its room. */
internal fun Modifier.folderFrame(row: TreeRow): Modifier =
    drawBehind {
            val rtl = layoutDirection == LayoutDirection.Rtl
            // Up to the next row.
            val on = TreeRow.SPACING.roundToPx()
            val content = size.height - row.bottom.toPx()
            for (card in row.cards) {
                val left = (if (rtl) card.end else card.start).toPx()
                val right = size.width - (if (rtl) card.start else card.end).toPx()
                val radius = CompassStyle.cardRadius.toPx()
                val top = if (card.first === row) row.top.toPx() else 0f
                val bottom = if (card.last === row) content + card.below.toPx() else size.height + on
                // The whole card's outline, past this row where it goes on, cut to the row.
                val outline =
                    Rect(
                        left,
                        if (card.first === row) top else top - 2 * radius,
                        right,
                        if (card.last === row) bottom else bottom + 2 * radius,
                    )
                clipRect(left, top, right, bottom) {
                    drawPath(
                        Path().apply { addRoundRect(RoundRect(outline, CornerRadius(radius))) },
                        card.color.copy(alpha = 0.14f),
                    )
                    val stroke = 1.dp.toPx()
                    drawPath(
                        Path().apply { addRoundRect(RoundRect(outline.deflate(stroke / 2), CornerRadius(radius - stroke / 2))) },
                        card.color.copy(alpha = 0.32f),
                        style = Stroke(stroke),
                    )
                }
            }
            for (line in row.lines) {
                val width = 2.dp.toPx()
                val x = if (rtl) size.width - line.x.toPx() else line.x.toPx()
                val first = line.first === row
                val last = line.last === row
                val bottom = if (last) content else size.height + on
                val outline = Rect(x - width / 2, if (first) 0f else -width, x + width / 2, if (last) bottom else bottom + width)
                clipRect(outline.left, 0f, outline.right, bottom) {
                    drawRoundRect(line.color, outline.topLeft, outline.size, CornerRadius(width / 2))
                }
            }
        }
        .padding(start = row.start, end = row.end, top = row.top, bottom = row.bottom)

/** Whether the node has an icon of its own that this version can show. */
internal val SidebarState.Node.hasGlyph: Boolean
    get() = hasLook && (emoji.isNotEmpty() || SpaceSymbols.find(symbol) != null)

/** A folder's or divider's own icon (hasGlyph): an emoji, or a symbol in its color. */
@Composable
internal fun NodeGlyph(node: SidebarState.Node) {
    if (node.emoji.isNotEmpty()) {
        Text(node.emoji, fontSize = 15.sp, maxLines = 1)
    } else {
        val symbol = SpaceSymbols.find(node.symbol) ?: return
        Sym(symbol.icon, 15f, node.lookColor ?: MaterialTheme.colorScheme.onSurface.copy(alpha = 0.7f))
    }
}

/** A divider's row (docs/design/sidebar.md, "Dividers"): this high, not a tab's. */
internal val DIVIDER_HEIGHT = 34.dp

/** A divider: its icon, its title, then a line to the end; with neither, only the line. */
@Composable
internal fun DividerLine(node: SidebarState.Node) {
    val name = node.title.ifEmpty { stringResource(R.string.compass_sidebar_divider) }
    Row(
        Modifier.fillMaxWidth().semantics(mergeDescendants = true) { contentDescription = name },
        verticalAlignment = Alignment.CenterVertically,
    ) {
        if (node.hasGlyph) {
            NodeGlyph(node)
            Spacer(Modifier.size(7.dp))
        }
        if (node.title.isNotEmpty()) {
            Text(
                node.title,
                style = MaterialTheme.typography.labelLarge,
                fontSize = 13.sp,
                color = MaterialTheme.colorScheme.onSurface.copy(alpha = 0.8f),
                maxLines = 1,
                overflow = TextOverflow.Ellipsis,
                // 10 before the line, which always shows.
                modifier =
                    Modifier.layout { measurable, constraints ->
                        val gap = 10.dp.roundToPx()
                        val text = measurable.measure(constraints.offset(horizontal = -gap - 16.dp.roundToPx()))
                        layout(text.width + gap, text.height) { text.placeRelative(0, 0) }
                    },
            )
        }
        Box(
            Modifier.weight(1f)
                .height(1.dp)
                .background(MaterialTheme.colorScheme.onSurface.copy(alpha = 0.2f))
        )
    }
}

/** The icons the sheet shows first; "…" has them all. */
private val GLYPHS =
    listOf(
        "chat", "work", "person", "code", "database", "graduation", "book", "map", "home", "music", "video", "camera",
        "globe", "bolt",
    )

private const val COLUMNS = 7

/**
 * "Icon and Color…" of a folder or divider: the palette, any other color, icons, and behind the
 * last two tiles every symbol and every emoji (the pickers of a space's icon). What changes shows
 * at once, and goes to the node (and sync) at most every 50 ms.
 */
@Composable
internal fun NodeLookSheet(
    open: Boolean,
    node: SidebarState.Node,
    onColor: (String) -> Unit,
    onIcon: (kind: String, value: String) -> Unit,
    onDismiss: () -> Unit,
) {
    // The sheet's own copy: what's dragged shows at once, the node follows.
    var color by remember(node.id, open) { mutableStateOf(Rgb.parse(node.color)) }
    var icon by remember(node.id, open) { mutableStateOf(node.icon()) }
    val push by rememberUpdatedState(onColor)
    var mixing by remember { mutableStateOf(false) }
    var choosingGlyph by remember { mutableStateOf(false) }
    var choosingEmoji by remember { mutableStateOf(false) }
    if (open) {
        var sent by remember(node.id) { mutableStateOf(color) }
        val send = {
            if (color != sent) {
                sent = color
                push(color?.hex ?: "")
            }
        }
        LaunchedEffect(node.id) {
            snapshotFlow { color }.collect {
                send()
                delay(50)
            }
        }
        DisposableEffect(node.id) { onDispose { send() } }
    }
    val pick = { kind: String, value: String ->
        icon = kind to value
        onIcon(kind, value)
    }
    val accent = color?.color ?: MaterialTheme.colorScheme.primary
    CompassSheet(open, onDismiss = onDismiss) {
        SheetTitle(node.title.ifEmpty { stringResource(R.string.compass_sidebar_divider) }, onDismiss)
        Column(Modifier.fillMaxWidth().verticalScroll(rememberScrollState()).padding(start = 16.dp, end = 16.dp, bottom = 16.dp)) {
            CardSection(stringResource(R.string.compass_sidebar_folder_color)) {
                Row(Modifier.fillMaxWidth().padding(horizontal = 6.dp, vertical = 4.dp)) {
                    Swatch(stringResource(R.string.compass_sidebar_folder_color_none), color == null, { color = null }) {
                        NoneSign(MaterialTheme.colorScheme.onSurface.copy(alpha = 0.5f), Modifier.size(26.dp))
                    }
                    for (i in 1 until SpaceTheme.PALETTE.size) {
                        val rgb = Rgb.parse(SpaceTheme.PALETTE[i]) ?: continue
                        Swatch(stringResource(SpaceTheme.PALETTE_NAMES[i]), color == rgb, { color = rgb }) {
                            Box(Modifier.size(26.dp).clip(CircleShape).background(rgb.color))
                        }
                    }
                }
                HorizontalDivider(Modifier.padding(horizontal = 16.dp))
                Row(
                    Modifier.fillMaxWidth().heightIn(min = 50.dp).clickable { mixing = true }.padding(horizontal = 16.dp),
                    verticalAlignment = Alignment.CenterVertically,
                ) {
                    Text(
                        stringResource(R.string.compass_theme_any_color),
                        style = MaterialTheme.typography.bodyLarge,
                        modifier = Modifier.weight(1f),
                    )
                    ColorWell(color?.color ?: GREY)
                }
            }
            Text(
                stringResource(R.string.compass_theme_icon),
                style = MaterialTheme.typography.titleSmall,
                color = MaterialTheme.colorScheme.primary,
                modifier = Modifier.padding(start = 16.dp, top = 16.dp, bottom = 8.dp).semantics { heading() },
            )
            Icons(node, icon, accent, pick, onMore = { choosingGlyph = true }, onEmoji = { choosingEmoji = true })
        }
    }
    AnyColorSheet(open && mixing, color, onColor = { color = it }) { mixing = false }
    SpaceGlyphPickerSheet(
        open && choosingGlyph,
        selected = if (icon.first == "symbol") icon.second else "",
        accent = accent,
        onPick = {
            pick("symbol", it)
            choosingGlyph = false
        },
        onDismiss = { choosingGlyph = false },
    )
    EmojiPickerSheet(
        open && choosingEmoji,
        selected = if (icon.first == "emoji") icon.second else "",
        onPick = {
            pick("emoji", it)
            choosingEmoji = false
        },
        onDismiss = { choosingEmoji = false },
    )
}

/** The node's icon now: "emoji", "symbol" or "" (none), and its value. */
private fun SidebarState.Node.icon(): Pair<String, String> =
    when {
        emoji.isNotEmpty() -> "emoji" to emoji
        symbol.isNotEmpty() -> "symbol" to symbol
        else -> "" to ""
    }

/** A sheet's title with Done beside it. */
@Composable
private fun SheetTitle(title: String, onDone: () -> Unit) {
    Row(
        Modifier.fillMaxWidth().padding(start = 24.dp, end = 12.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        Text(
            title,
            style = MaterialTheme.typography.titleLarge,
            maxLines = 1,
            overflow = TextOverflow.Ellipsis,
            modifier = Modifier.weight(1f).semantics { heading() },
        )
        TextButton(onClick = onDone) { Text(stringResource(R.string.compass_done)) }
    }
}

@Composable
private fun RowScope.Swatch(name: String, selected: Boolean, onClick: () -> Unit, fill: @Composable () -> Unit) {
    Box(
        Modifier.weight(1f)
            .heightIn(min = 44.dp)
            .clickable(onClick = onClick)
            .semantics {
                contentDescription = name
                this.selected = selected
            },
        contentAlignment = Alignment.Center,
    ) {
        Box(
            Modifier.border(2.dp, MaterialTheme.colorScheme.onSurface.copy(alpha = if (selected) 0.7f else 0f), CircleShape)
                .padding(4.dp)
        ) {
            fill()
        }
    }
}

/** The color in a ring of every hue. */
@Composable
private fun ColorWell(color: Color) {
    val gap = CompassStyle.cardFill()
    Canvas(Modifier.size(30.dp)) {
        val hues = (0..12).map { Rgb.fromHsl(Rgb.Hsl(it * 30.0, 0.9, 0.55)).color }
        drawCircle(Brush.sweepGradient(hues))
        drawCircle(gap, size.minDimension / 2 - 3.dp.toPx())
        drawCircle(color, size.minDimension / 2 - 5.dp.toPx())
    }
}

/** A circle with a line through it: none. */
@Composable
private fun NoneSign(color: Color, modifier: Modifier) {
    Canvas(modifier) {
        val stroke = 1.5.dp.toPx()
        drawCircle(color, (size.minDimension - stroke) / 2, style = Stroke(stroke))
        // Between the circle's edges, at 45 degrees.
        val inset = size.minDimension * 0.15f
        drawLine(color, Offset(inset, size.height - inset), Offset(size.width - inset, inset), stroke)
    }
}

/** The usual folder (a divider: no icon), GLYPHS, every symbol, and the emoji, seven to a row. */
@Composable
private fun Icons(
    node: SidebarState.Node,
    icon: Pair<String, String>,
    accent: Color,
    onPick: (kind: String, value: String) -> Unit,
    onMore: () -> Unit,
    onEmoji: () -> Unit,
) {
    val glyph = if (icon.first == "symbol") SpaceSymbols.find(icon.second) else null
    // Chosen from all of them, and not in the grid: "…" shows it.
    val other = glyph?.takeIf { it.name !in GLYPHS }
    val tiles = buildList<@Composable (Modifier) -> Unit> {
        add { modifier ->
            // Also for a symbol this version doesn't know.
            val none = icon.first == "" || (icon.first == "symbol" && glyph == null)
            val name = if (node.isDivider) R.string.compass_space_icon_none else R.string.compass_sidebar_folder_icon
            LookTile(stringResource(name), none, accent, modifier, { onPick("", "") }) { tint ->
                if (node.isDivider) NoneSign(tint, Modifier.size(20.dp)) else Sym(R.drawable.compass_sym_folder, 17f, tint)
            }
        }
        for (symbol in GLYPHS.mapNotNull(SpaceSymbols::find)) {
            add { modifier ->
                LookTile(symbol.label, icon == ("symbol" to symbol.name), accent, modifier, { onPick("symbol", symbol.name) }) { tint ->
                    Sym(symbol.icon, 17f, tint)
                }
            }
        }
        add { modifier ->
            val name = stringResource(R.string.compass_space_glyph_button)
            LookTile(other?.let { "$name, ${it.label}" } ?: name, other != null, accent, modifier, onMore) { tint ->
                Sym(other?.icon ?: R.drawable.compass_sym_more_horiz, 17f, tint)
            }
        }
        add { modifier ->
            LookTile(stringResource(R.string.compass_space_icon_emoji), icon.first == "emoji", accent, modifier, onEmoji) {
                Text(if (icon.first == "emoji") icon.second else "🙂", fontSize = 18.sp)
            }
        }
    }
    Column(verticalArrangement = Arrangement.spacedBy(8.dp)) {
        for (row in tiles.chunked(COLUMNS)) {
            Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                for (tile in row) tile(Modifier.weight(1f))
                repeat(COLUMNS - row.size) { Spacer(Modifier.weight(1f)) }
            }
        }
    }
}

@Composable
private fun LookTile(
    label: String,
    selected: Boolean,
    accent: Color,
    modifier: Modifier,
    onClick: () -> Unit,
    content: @Composable (tint: Color) -> Unit,
) {
    val shape = RoundedCornerShape(16.dp)
    Box(
        modifier
            .aspectRatio(1f)
            .clip(shape)
            .background(if (selected) accent.copy(alpha = 0.16f) else CompassStyle.cardFill())
            .border(2.dp, if (selected) accent else Color.Transparent, shape)
            .clickable(onClick = onClick)
            .semantics {
                contentDescription = label
                this.selected = selected
            },
        contentAlignment = Alignment.Center,
    ) {
        content(if (selected) accent else MaterialTheme.colorScheme.onSurfaceVariant)
    }
}

/** Any Color: the theme editor's pad (hue and saturation) and lightness, for one color. */
@Composable
private fun AnyColorSheet(open: Boolean, color: Rgb?, onColor: (Rgb) -> Unit, onDismiss: () -> Unit) {
    CompassSheet(open, onDismiss = onDismiss) {
        val theme = SpaceTheme(listOfNotNull(color))
        SheetTitle(stringResource(R.string.compass_theme_any_color), onDismiss)
        Column(
            Modifier.fillMaxWidth().padding(16.dp),
            verticalArrangement = Arrangement.spacedBy(16.dp),
            horizontalAlignment = Alignment.CenterHorizontally,
        ) {
            ThemePad(theme, Modifier.widthIn(max = 300.dp).padding(horizontal = 24.dp)) { it.color?.let(onColor) }
            if (color != null) {
                val hsl = color.hsl
                SliderRow(stringResource(R.string.compass_theme_lightness), R.drawable.compass_sym_light_mode, hsl.lightness, theme.accent) {
                    onColor(Rgb.fromHsl(hsl.copy(lightness = it)))
                }
            }
        }
    }
}
