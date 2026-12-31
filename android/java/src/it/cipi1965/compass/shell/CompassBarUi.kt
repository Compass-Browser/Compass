// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

package it.cipi1965.compass.shell

import android.content.Context
import android.view.View
import androidx.annotation.DrawableRes
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.combinedClickable
import androidx.compose.foundation.gestures.detectDragGestures
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.isSystemInDarkTheme
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.material3.DropdownMenu
import androidx.compose.material3.DropdownMenuItem
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.SideEffect
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.toArgb
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.alpha
import androidx.compose.ui.draw.clip
import androidx.compose.ui.draw.scale
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Rect
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.layout.boundsInParent
import androidx.compose.ui.layout.onGloballyPositioned
import androidx.compose.ui.platform.ComposeView
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.lifecycle.LifecycleOwner
import androidx.lifecycle.setViewTreeLifecycleOwner
import androidx.savedstate.SavedStateRegistryOwner
import androidx.savedstate.setViewTreeSavedStateRegistryOwner
import it.cipi1965.compass.R
import kotlin.math.abs

/**
 * Compass's bottom bar, as the iOS app's (BrowserScreen.swift): the sidebar, back, forward, the
 * address, new tab and the page menu, in a frosted capsule. Swiping up on it opens, by where the finger starts,
 * the tab picker (left of the address), the sidebar (on it) or the command bar (right of it);
 * swiping sideways goes to the next or previous tab. A long press on the address has the page's
 * quick actions, one on + a new incognito tab.
 */
object CompassBarUi {
    interface Actions {
        fun showSidebar()

        /** The sidebar button (wide windows): hides or shows the docked pane. */
        fun toggleSidebar()

        fun openAddress()

        fun showTabs()

        fun newTab()

        fun newIncognitoTab()

        fun goBack()

        fun goForward()

        /** The tab |offset| places over in the window's tabs (a swipe on the bar). */
        fun switchTab(offset: Int)

        fun showMenu()

        /** The bar's color, for the strip Chrome paints under the system's navigation bar. */
        fun backgroundColorChanged(color: Int)

        fun reload()

        fun copyUrl()

        fun share()

        fun findInPage()

        /** Reader mode: shows the article, or goes back to the page. */
        fun toggleReader()

        fun toggleDesktopSite()

    }

    /** The bar as a view for Chrome's layout. */
    @JvmStatic
    fun createView(
        context: Context,
        lifecycleOwner: LifecycleOwner,
        savedStateOwner: SavedStateRegistryOwner,
        state: CompassBarState,
        actions: Actions,
    ): View {
        val view = ComposeView(context)
        view.setViewTreeLifecycleOwner(lifecycleOwner)
        view.setViewTreeSavedStateRegistryOwner(savedStateOwner)
        view.setContent {
            CompassTheme(dark = state.incognito || isSystemInDarkTheme()) {
                val background = MaterialTheme.colorScheme.surface.toArgb()
                SideEffect { actions.backgroundColorChanged(background) }
                Bar(state, actions)
            }
        }
        return view
    }
}

@Composable
private fun Bar(state: CompassBarState, actions: CompassBarUi.Actions) {
    var pill by remember { mutableStateOf<Rect?>(null) }
    Box(
        // No strip behind the capsule: it floats over the page, which runs under it (CompassBar
        // keeps it clear of the system's navigation bar).
        Modifier.fillMaxSize()
            .padding(start = 12.dp, end = 12.dp, top = 4.dp, bottom = 4.dp),
        contentAlignment = Alignment.Center,
    ) {
        Row(
            Modifier.fillMaxWidth()
                .height(54.dp)
                .floatingGlass(CircleShape)
                // Inside the padding: the drag's coordinates are the pill's.
                .padding(5.dp)
                .pointerInput(Unit) {
                    var start = Offset.Zero
                    var total = Offset.Zero
                    detectDragGestures(
                        onDragStart = {
                            start = it
                            total = Offset.Zero
                        },
                        onDragEnd = {
                            if (abs(total.x) > abs(total.y)) {
                                // Sideways: the next or previous tab.
                                if (abs(total.x) > 48.dp.toPx()) actions.switchTab(if (total.x < 0) 1 else -1)
                            } else if (total.y < -30.dp.toPx()) {
                                // Up: by where the finger started (thirds until the address is laid out).
                                val p = pill
                                val third = size.width / 3f
                                val left = p?.left ?: third
                                val right = p?.right ?: (2 * third)
                                when {
                                    start.x < left -> actions.showTabs()
                                    start.x <= right -> actions.showSidebar()
                                    else -> actions.newTab()
                                }
                            }
                        },
                    ) { change, amount ->
                        change.consume()
                        total += amount
                    }
                },
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(2.dp),
        ) {
            // The sidebar's button: a wide window's pane, as on iPad (BrowserScreen.swift), hides
            // or shows; on a phone it opens the sidebar (tabs, favorites, Easels), which a swipe
            // up on the address opens too, unseen (issue #30). Settings can take the phone's away.
            if (state.sidebarDocked || state.sidebarButton) {
                val label =
                    stringResource(
                        if (state.sidebarDocked && state.sidebarShown) R.string.compass_bar_hide_sidebar
                        else R.string.compass_bar_show_sidebar
                    )
                // Material's glyph has its panel on the right; Compass's pane is at the start
                // (autoMirrored flips it back in right-to-left layouts, where the pane is on the
                // right).
                BarIcon(R.drawable.compass_sym_view_sidebar, true, label = label, mirrored = true) {
                    if (state.sidebarDocked) actions.toggleSidebar() else actions.showSidebar()
                }
            }
            BarIcon(R.drawable.compass_sym_arrow_back, state.canGoBack) { actions.goBack() }
            BarIcon(R.drawable.compass_sym_arrow_forward, state.canGoForward) { actions.goForward() }
            AddressPill(
                state,
                actions,
                // The pill's place, for the swipe's zones.
                Modifier.weight(1f).onGloballyPositioned { pill = it.boundsInParent() },
            )
            NewTabButton(actions)
            BarIcon(R.drawable.compass_sym_more_horiz, true) { actions.showMenu() }
        }
    }
}

/** A bar button: an 18 pt glyph in a 40×44 target, faint while it can't act (BarIcon). */
@Composable
private fun BarIcon(
    @DrawableRes icon: Int,
    enabled: Boolean,
    label: String? = null,
    // Drawn mirrored (the sidebar glyph, whose panel is on the right).
    mirrored: Boolean = false,
    onLongClick: (() -> Unit)? = null,
    onClick: () -> Unit,
) {
    Box(
        Modifier.size(width = 40.dp, height = 44.dp)
            .clip(CircleShape)
            .combinedClickable(enabled = enabled, onLongClick = onLongClick, onClick = onClick)
            .then(if (label != null) Modifier.semantics { contentDescription = label } else Modifier),
        contentAlignment = Alignment.Center,
    ) {
        Sym(
            icon,
            18f,
            modifier =
                Modifier.alpha(if (enabled) 1f else 0.3f)
                    .then(if (mirrored) Modifier.scale(scaleX = -1f, scaleY = 1f) else Modifier),
        )
    }
}

@Composable
private fun NewTabButton(actions: CompassBarUi.Actions) {
    var menu by remember { mutableStateOf(false) }
    Box {
        BarIcon(R.drawable.compass_sym_add, true, onLongClick = { menu = true }) { actions.newTab() }
        DropdownMenu(expanded = menu, onDismissRequest = { menu = false }) {
            MenuItem(stringResource(R.string.compass_new_tab), R.drawable.compass_sym_add) {
                menu = false
                actions.newTab()
            }
            MenuItem(stringResource(R.string.compass_bar_new_incognito_tab), R.drawable.compass_sym_eyeglasses) {
                menu = false
                actions.newIncognitoTab()
            }
        }
    }
}

/** The address: the site's icon and host, or the search prompt (BrowserScreen.swift, addressPill). */
@Composable
private fun AddressPill(state: CompassBarState, actions: CompassBarUi.Actions, modifier: Modifier) {
    var menu by remember { mutableStateOf(false) }
    val empty = state.host.isEmpty()
    Box(modifier) {
        Row(
            Modifier.fillMaxWidth()
                .height(44.dp)
                .clip(CircleShape)
                .background(MaterialTheme.colorScheme.surfaceContainerHighest)
                .combinedClickable(
                    interactionSource = remember { MutableInteractionSource() },
                    indication = null,
                    onLongClick = if (empty) null else ({ menu = true }),
                    onClick = { actions.openAddress() },
                )
                .padding(horizontal = 14.dp),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(7.dp),
        ) {
            if (empty) {
                Sym(R.drawable.compass_sym_search, 14f, MaterialTheme.colorScheme.onSurface.copy(alpha = 0.5f))
                Text(
                    stringResource(R.string.compass_bar_search_or_enter_address),
                    fontSize = 16.sp,
                    color = MaterialTheme.colorScheme.onSurfaceVariant,
                    maxLines = 1,
                    overflow = TextOverflow.Ellipsis,
                )
            } else {
                SiteIcon(state.url, 16.dp)
                Text(
                    state.host.removePrefix("www."),
                    fontSize = 16.sp,
                    fontWeight = FontWeight.Medium,
                    maxLines = 1,
                    overflow = TextOverflow.Ellipsis,
                    modifier = Modifier.weight(1f),
                )
                // Reader: a book at the pill's end while the page is an article or in Reader
                // (iOS's), on a tinted circle while in Reader.
                if (state.readerable || state.inReader) {
                    Box(
                        Modifier.size(32.dp)
                            .clip(CircleShape)
                            .background(
                                if (state.inReader) MaterialTheme.colorScheme.primaryContainer
                                else Color.Transparent
                            )
                            .clickable { actions.toggleReader() },
                        contentAlignment = Alignment.Center,
                    ) {
                        Sym(
                            R.drawable.compass_sym_menu_book,
                            14f,
                            if (state.inReader) MaterialTheme.colorScheme.onPrimaryContainer
                            else MaterialTheme.colorScheme.onSurfaceVariant,
                        )
                    }
                }
            }
        }
        DropdownMenu(expanded = menu, onDismissRequest = { menu = false }) {
            MenuItem(stringResource(R.string.compass_reload), R.drawable.compass_sym_refresh) {
                menu = false
                actions.reload()
            }
            MenuItem(stringResource(R.string.compass_bar_copy_url), R.drawable.compass_sym_content_copy) {
                menu = false
                actions.copyUrl()
            }
            MenuItem(stringResource(R.string.compass_share), R.drawable.compass_sym_share) {
                menu = false
                actions.share()
            }
            MenuItem(stringResource(R.string.compass_bar_find_on_page), R.drawable.compass_sym_search) {
                menu = false
                actions.findInPage()
            }
            if (state.readerable || state.inReader) {
                MenuItem(stringResource(if (state.inReader) R.string.compass_bar_hide_reader else R.string.compass_bar_show_reader), R.drawable.compass_sym_menu_book) {
                    menu = false
                    actions.toggleReader()
                }
            }
            if (state.desktopSite) {
                MenuItem(stringResource(R.string.compass_bar_request_mobile_site), R.drawable.compass_sym_smartphone) {
                    menu = false
                    actions.toggleDesktopSite()
                }
            } else {
                MenuItem(stringResource(R.string.compass_bar_request_desktop_site), R.drawable.compass_sym_desktop_windows) {
                    menu = false
                    actions.toggleDesktopSite()
                }
            }
        }
    }
}

/** A Material menu item: its icon leading. */
@Composable
internal fun MenuItem(label: String, @DrawableRes icon: Int, destructive: Boolean = false, onClick: () -> Unit) {
    MenuItem(label, { Sym(icon, 17f, it) }, destructive, onClick)
}

/** With an |icon| that isn't a symbol, drawn in the color it's given. */
@Composable
internal fun MenuItem(label: String, icon: @Composable (Color) -> Unit, destructive: Boolean = false, onClick: () -> Unit) {
    val color = if (destructive) MaterialTheme.colorScheme.error else MaterialTheme.colorScheme.onSurface
    DropdownMenuItem(
        text = { Text(label, style = MaterialTheme.typography.bodyLarge, color = color) },
        leadingIcon = {
            icon(if (destructive) color else MaterialTheme.colorScheme.onSurfaceVariant)
        },
        onClick = onClick,
    )
}
