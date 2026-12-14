// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

package it.cipi1965.compass.shell

import android.content.Context
import android.graphics.Rect
import android.view.View
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.gestures.detectDragGestures
import androidx.compose.foundation.gestures.detectDragGesturesAfterLongPress
import androidx.compose.foundation.gestures.detectTapGestures
import androidx.compose.foundation.layout.width
import androidx.compose.runtime.remember
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.graphics.graphicsLayer
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.layout.onSizeChanged
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.zIndex
import it.cipi1965.compass.R
import kotlin.math.roundToInt
import androidx.compose.foundation.isSystemInDarkTheme
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.offset
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.platform.ComposeView
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.IntOffset
import androidx.compose.ui.unit.dp
import androidx.lifecycle.LifecycleOwner
import androidx.lifecycle.setViewTreeLifecycleOwner
import androidx.savedstate.SavedStateRegistryOwner
import androidx.savedstate.setViewTreeSavedStateRegistryOwner

/**
 * A split's chrome (SplitView): each pane's title strip and the front pane's outline, in the
 * space's accent, and the handles on the lines between panes; or, for three or four panes on a
 * phone, the pane picker. Only the strips, the handles and the picker take touches: the pages
 * under the rest get them.
 */
object SplitUi {
    enum class Mode { NONE, TOGETHER, PICKER }

    /** A pane: its entry, and where it is in the window (px; empty in the picker). */
    class Pane(
        @JvmField val id: String,
        @JvmField val title: String,
        @JvmField val url: String,
        @JvmField val front: Boolean,
        @JvmField val rect: Rect,
    )

    /**
     * A line between panes (SplitGeometry.Divider): a column line (|vertical|) at x |position|
     * from y |from| to |to|, else a row line at y |position| (px).
     */
    class Divider(
        @JvmField val id: Int,
        @JvmField val vertical: Boolean,
        @JvmField val position: Int,
        @JvmField val from: Int,
        @JvmField val to: Int,
    )

    interface Listener {
        /** A tap on a pane's strip, or in the picker: that pane comes to the front. */
        fun onFront(paneId: String)

        /** Line |divider| dragged to |position| (px along its axis, in the window). */
        fun onResize(divider: Int, position: Float)

        /** The drag of a line ended. */
        fun onResizeEnd()

        /** A line double-tapped: the panes share the window evenly again. */
        fun onResetSize()

        /** A pane's strip (or picker segment) dragged along the split: before |beforeId|. */
        fun onMovePane(paneId: String, beforeId: String)

        /** A pane's strip dragged onto another pane in a grid (or a split of two): they swap. */
        fun onSwapPanes(paneId: String, otherId: String)
    }

    class State {
        var mode by mutableStateOf(Mode.NONE)
        var panes by mutableStateOf<List<Pane>>(emptyList())
        var stripPx by mutableIntStateOf(0)
        var pickerPx by mutableIntStateOf(0)
        /** The space's accent (ARGB); 0: the theme's primary. */
        var accent by mutableIntStateOf(0)
        /** How the panes are laid out: SplitGeometry.SIDE_BY_SIDE, STACKED or GRID. */
        var layout by mutableIntStateOf(0)
        /** The lines between panes, which resize them. */
        var dividers by mutableStateOf<List<Divider>>(emptyList())

        fun show(mode: Mode, panes: List<Pane>, stripPx: Int, pickerPx: Int) {
            this.mode = mode
            this.panes = panes
            this.stripPx = stripPx
            this.pickerPx = pickerPx
        }

        fun hide() {
            mode = Mode.NONE
            panes = emptyList()
        }
    }

    @JvmStatic
    fun createView(
        context: Context,
        lifecycleOwner: LifecycleOwner,
        savedStateOwner: SavedStateRegistryOwner,
        state: State,
        listener: Listener,
    ): View {
        val view = ComposeView(context)
        view.setViewTreeLifecycleOwner(lifecycleOwner)
        view.setViewTreeSavedStateRegistryOwner(savedStateOwner)
        view.setContent { CompassTheme(dark = isSystemInDarkTheme()) { SplitOverlay(state, listener) } }
        return view
    }
}

@Composable
private fun SplitOverlay(state: SplitUi.State, listener: SplitUi.Listener) {
    val accent = if (state.accent != 0) Color(state.accent) else MaterialTheme.colorScheme.primary
    when (state.mode) {
        SplitUi.Mode.NONE -> {}
        SplitUi.Mode.TOGETHER -> Box(Modifier.fillMaxSize()) {
            val panes = state.panes
            for (pane in panes) {
                PaneFrame(pane, state.stripPx, accent, listener, panes, state.layout)
            }
            for (divider in state.dividers) ResizeHandle(divider, accent, listener)
        }
        // In a box: the view's own constraints are exact, which a height alone can't change.
        SplitUi.Mode.PICKER -> Box(Modifier.fillMaxSize()) { PanePicker(state, accent, listener) }
    }
}

/** A pane shown with the others: its strip, and the outline when it's in front. */
@Composable
private fun PaneFrame(
    pane: SplitUi.Pane,
    stripPx: Int,
    accent: Color,
    listener: SplitUi.Listener,
    panes: List<SplitUi.Pane>,
    layout: Int,
) {
    val density = LocalDensity.current
    val r = pane.rect
    // A long press on the strip picks the pane up. Dropped on another pane: in a row or a
    // column, before or after it (the half it's dropped on); in a grid or a split of two, they
    // swap.
    var drag by remember(pane.id) { mutableStateOf(Offset.Zero) }
    var dragging by remember(pane.id) { mutableStateOf(false) }
    Box(
        Modifier.zIndex(if (dragging) 1f else 0f)
            .offset { IntOffset(r.left + drag.x.roundToInt(), r.top + drag.y.roundToInt()) }
            .graphicsLayer { alpha = if (dragging) 0.85f else 1f }
            .size(with(density) { r.width().toDp() }, with(density) { r.height().toDp() })
            .then(if (pane.front) Modifier.border(2.dp, accent) else Modifier)
    ) {
        Row(
            Modifier.fillMaxWidth()
                .height(with(density) { stripPx.toDp() })
                .background(
                    if (pane.front) accent.copy(alpha = 0.18f).compositeOver(MaterialTheme.colorScheme.surface)
                    else MaterialTheme.colorScheme.surfaceContainerHigh
                )
                .pointerInput(pane.id, panes.map { it.id }, layout) {
                    detectDragGesturesAfterLongPress(
                        onDragStart = { dragging = true },
                        onDrag = { change, amount ->
                            change.consume()
                            drag += amount
                        },
                        onDragEnd = {
                            // Where the strip's middle ended up.
                            val x = r.left + r.width() / 2f + drag.x
                            val y = r.top + stripPx / 2f + drag.y
                            val target = panes.firstOrNull {
                                it.id != pane.id && it.rect.contains(x.roundToInt(), y.roundToInt())
                            }
                            if (target != null) {
                                if (layout == SplitGeometry.GRID || panes.size == 2) {
                                    listener.onSwapPanes(pane.id, target.id)
                                } else {
                                    val after = if (layout == SplitGeometry.STACKED) {
                                        y > target.rect.exactCenterY()
                                    } else {
                                        x > target.rect.exactCenterX()
                                    }
                                    val order = panes.map { it.id }.filter { it != pane.id }
                                    val index = order.indexOf(target.id) + if (after) 1 else 0
                                    listener.onMovePane(pane.id, order.getOrNull(index) ?: "")
                                }
                            }
                            drag = Offset.Zero
                            dragging = false
                        },
                        onDragCancel = {
                            drag = Offset.Zero
                            dragging = false
                        },
                    )
                }
                .clickable { if (!pane.front) listener.onFront(pane.id) }
                .padding(horizontal = 12.dp),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(8.dp),
        ) {
            SiteIcon(pane.url, 16.dp)
            Text(
                pane.title.ifEmpty { pane.url }.ifEmpty { stringResource(R.string.compass_untitled) },
                style = MaterialTheme.typography.labelLarge,
                fontWeight = if (pane.front) FontWeight.SemiBold else FontWeight.Normal,
                color = MaterialTheme.colorScheme.onSurface.copy(alpha = if (pane.front) 1f else 0.7f),
                maxLines = 1,
                overflow = TextOverflow.Ellipsis,
            )
        }
    }
}

/**
 * The handle on a line between panes: dragged, it moves the line (SplitView keeps each pane a
 * fair size); a double tap shares the window evenly again.
 */
@Composable
private fun ResizeHandle(divider: SplitUi.Divider, accent: Color, listener: SplitUi.Listener) {
    val density = LocalDensity.current
    val touchPx = with(density) { 28.dp.roundToPx() }
    var line by remember(divider.id) { mutableStateOf(divider.position.toFloat()) }
    var active by remember(divider.id) { mutableStateOf(false) }
    if (!active) line = divider.position.toFloat()
    val length = with(density) { (divider.to - divider.from).toDp() }
    val description = stringResource(R.string.compass_split_resize)
    Box(
        Modifier.offset {
                if (divider.vertical) IntOffset(divider.position - touchPx / 2, divider.from)
                else IntOffset(divider.from, divider.position - touchPx / 2)
            }
            .then(
                if (divider.vertical) Modifier.width(with(density) { touchPx.toDp() }).height(length)
                else Modifier.width(length).height(with(density) { touchPx.toDp() })
            )
            .semantics { contentDescription = description }
            .pointerInput(divider.id, divider.vertical) {
                detectTapGestures(onDoubleTap = { listener.onResetSize() })
            }
            .pointerInput(divider.id, divider.vertical) {
                detectDragGestures(
                    onDragStart = { active = true },
                    onDrag = { change, amount ->
                        change.consume()
                        line += if (divider.vertical) amount.x else amount.y
                        listener.onResize(divider.id, line)
                    },
                    onDragEnd = {
                        active = false
                        listener.onResizeEnd()
                    },
                    onDragCancel = {
                        active = false
                        listener.onResizeEnd()
                    },
                )
            },
        contentAlignment = Alignment.Center,
    ) {
        Box(
            Modifier.then(
                    if (divider.vertical) Modifier.size(width = 5.dp, height = 40.dp)
                    else Modifier.size(width = 40.dp, height = 5.dp)
                )
                .clip(RoundedCornerShape(50))
                .background(if (active) accent else MaterialTheme.colorScheme.outline)
        )
    }
}

/** A split of three or four: one segment per pane, the shown one selected. */
@Composable
private fun PanePicker(state: SplitUi.State, accent: Color, listener: SplitUi.Listener) {
    val density = LocalDensity.current
    Box(
        Modifier.fillMaxWidth()
            .height(with(density) { state.pickerPx.toDp() })
            .background(MaterialTheme.colorScheme.surface)
            .padding(horizontal = 12.dp, vertical = 8.dp)
    ) {
        Row(
            Modifier.fillMaxSize()
                .clip(RoundedCornerShape(50))
                .background(MaterialTheme.colorScheme.surfaceContainerHighest)
                .padding(3.dp),
            horizontalArrangement = Arrangement.spacedBy(3.dp),
        ) {
            val panes = state.panes
            for ((index, pane) in panes.withIndex()) {
                // A long press picks the segment up; dropped, the pane moves to that place.
                var drag by remember(pane.id) { mutableStateOf(0f) }
                var width by remember(pane.id) { mutableIntStateOf(1) }
                Row(
                    Modifier.weight(1f)
                        .zIndex(if (drag != 0f) 1f else 0f)
                        .onSizeChanged { width = it.width.coerceAtLeast(1) }
                        .offset { IntOffset(drag.roundToInt(), 0) }
                        .pointerInput(pane.id, panes.size) {
                            detectDragGesturesAfterLongPress(
                                onDrag = { change, amount ->
                                    change.consume()
                                    drag += amount.x
                                },
                                onDragEnd = {
                                    val to = (index + (drag / width).roundToInt()).coerceIn(0, panes.size - 1)
                                    if (to != index) {
                                        val order = panes.map { it.id }.toMutableList()
                                        order.removeAt(index)
                                        order.add(to, pane.id)
                                        listener.onMovePane(pane.id, order.getOrNull(to + 1) ?: "")
                                    }
                                    drag = 0f
                                },
                                onDragCancel = { drag = 0f },
                            )
                        }
                        .fillMaxHeight()
                        .clip(RoundedCornerShape(50))
                        .background(if (pane.front) MaterialTheme.colorScheme.surface else Color.Transparent)
                        .then(if (pane.front) Modifier.border(1.5.dp, accent, RoundedCornerShape(50)) else Modifier)
                        .clickable { if (!pane.front) listener.onFront(pane.id) }
                        .padding(horizontal = 8.dp),
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.spacedBy(6.dp, Alignment.CenterHorizontally),
                ) {
                    SiteIcon(pane.url, 14.dp)
                    Text(
                        pane.title.ifEmpty { stringResource(R.string.compass_untitled) },
                        style = MaterialTheme.typography.labelMedium,
                        fontWeight = if (pane.front) FontWeight.SemiBold else FontWeight.Normal,
                        maxLines = 1,
                        overflow = TextOverflow.Ellipsis,
                    )
                }
            }
        }
    }
}

private fun Color.compositeOver(background: Color): Color {
    val a = alpha
    return Color(
        red * a + background.red * (1 - a),
        green * a + background.green * (1 - a),
        blue * a + background.blue * (1 - a),
    )
}
