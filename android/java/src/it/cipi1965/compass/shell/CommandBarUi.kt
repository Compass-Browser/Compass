// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

package it.cipi1965.compass.shell

import android.content.Context
import android.view.View
import androidx.activity.OnBackPressedDispatcherOwner
import androidx.activity.compose.BackHandler
import androidx.activity.setViewTreeOnBackPressedDispatcherOwner
import androidx.compose.animation.AnimatedVisibility
import androidx.compose.ui.graphics.CompositingStrategy
import androidx.compose.ui.graphics.graphicsLayer
import androidx.compose.animation.core.animateFloat
import androidx.compose.animation.EnterExitState
import androidx.compose.animation.AnimatedVisibilityScope
import androidx.compose.animation.EnterTransition
import androidx.compose.animation.ExitTransition
import androidx.compose.animation.core.CubicBezierEasing
import androidx.compose.animation.core.MutableTransitionState
import androidx.compose.animation.core.tween
import androidx.compose.animation.fadeIn
import androidx.compose.animation.fadeOut
import androidx.compose.animation.slideInVertically
import androidx.compose.foundation.layout.BoxWithConstraints
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.TransformOrigin
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.platform.LocalFocusManager
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.isSystemInDarkTheme
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.WindowInsets
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.foundation.layout.ime
import androidx.compose.foundation.layout.navigationBars
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.statusBars
import androidx.compose.foundation.layout.union
import androidx.compose.foundation.layout.windowInsetsPadding
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.material3.IconButton
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.text.BasicTextField
import androidx.compose.foundation.text.KeyboardActions
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Switch
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.focus.FocusRequester
import androidx.compose.ui.focus.focusRequester
import androidx.compose.ui.graphics.SolidColor
import androidx.compose.ui.platform.ComposeView
import androidx.compose.ui.platform.LocalSoftwareKeyboardController
import androidx.compose.ui.text.TextRange
import androidx.compose.ui.text.input.ImeAction
import androidx.compose.ui.text.input.KeyboardCapitalization
import androidx.compose.ui.text.input.KeyboardType
import androidx.compose.ui.text.input.TextFieldValue
import androidx.compose.ui.unit.dp
import androidx.lifecycle.LifecycleOwner
import androidx.lifecycle.setViewTreeLifecycleOwner
import androidx.savedstate.SavedStateRegistryOwner
import androidx.savedstate.setViewTreeSavedStateRegistryOwner
import androidx.compose.foundation.text.input.TextFieldLineLimits
import androidx.compose.foundation.text.input.TextFieldState
import androidx.compose.foundation.text.input.clearText
import androidx.compose.runtime.snapshotFlow
import it.cipi1965.compass.R
import it.cipi1965.compass.ui.CardGroup
import it.cipi1965.compass.ui.CardSection
import it.cipi1965.compass.ui.CardRow

/**
 * The command bar, as the iOS app's (CommandBar.swift): a sheet in the space's tint with the field
 * ("New tab in <space>", or "Go to" for the page's address, all selected) and cards: the typed
 * address or search, the sidebar's entries to switch to, search suggestions, history and tabs on
 * other devices. On a wide window (the sidebar docked) it's a panel floating over the page, as on
 * the desktop. Both come and go with an animation.
 */
object CommandBarUi {
    interface Listener {
        fun onTextChanged(text: String)

        fun onSuggestionClicked(index: Int)

        fun onEntryClicked(id: String, url: String)

        /** A tab on another device: opens its page as a new Today entry. */
        fun onDeviceTabClicked(url: String)

        fun onSubmit(text: String)

        /** Ask Claude the typed question (Ask in the command bar). */
        fun onAsk()

        /** "About this page" on Ask's row: the page's title and host go with the question. */
        fun onAboutPage(on: Boolean)

        /** Continue in Chat: the Claude sheet, on a chat that starts with the question and answer. */
        fun onContinueInChat()

        fun onDismiss()

        /** The closing animation is over: the view can go. */
        fun onClosed()
    }

    @JvmStatic
    fun createView(
        context: Context,
        lifecycleOwner: LifecycleOwner,
        savedStateOwner: SavedStateRegistryOwner,
        backOwner: OnBackPressedDispatcherOwner,
        state: CommandBarState,
        listener: Listener,
    ): View {
        val view = ComposeView(context)
        view.setViewTreeLifecycleOwner(lifecycleOwner)
        view.setViewTreeSavedStateRegistryOwner(savedStateOwner)
        view.setViewTreeOnBackPressedDispatcherOwner(backOwner)
        view.setContent {
            SpaceThemed(if (state.incognito) null else state.theme, forceDark = state.incognito) {
                CommandBarHost(state, listener)
            }
        }
        return view
    }
}

// Material 3's emphasized easing: in fast and settling; out quick.
private val EmphasizedDecelerate = CubicBezierEasing(0.05f, 0.7f, 0.1f, 1f)
private val EmphasizedAccelerate = CubicBezierEasing(0.3f, 0f, 0.8f, 0.15f)

/**
 * Shows the bar while |state.open|, animated in and out, and tells the listener when it has gone
 * (CommandBar hides its view then). The keyboard goes as it starts closing.
 */
@Composable
private fun CommandBarHost(state: CommandBarState, listener: CommandBarUi.Listener) {
    val visible = remember { MutableTransitionState(false) }
    visible.targetState = state.open
    val keyboard = LocalSoftwareKeyboardController.current
    val focus = LocalFocusManager.current
    LaunchedEffect(state.open) {
        if (!state.open) {
            keyboard?.hide()
            focus.clearFocus()
        }
    }
    LaunchedEffect(visible.isIdle, visible.currentState) {
        if (visible.isIdle && !visible.currentState) listener.onClosed()
    }
    // The children animate themselves (animateEnterExit); this keeps them until they're done.
    AnimatedVisibility(visible, enter = EnterTransition.None, exit = ExitTransition.None) {
        BackHandler(enabled = state.open) { listener.onDismiss() }
        if (state.wide) FloatingCommandBar(state, listener) else FullScreenCommandBar(state, listener)
    }
}

/** A phone: Material's full-screen search, the field at the top, the results under it. */
@Composable
private fun AnimatedVisibilityScope.FullScreenCommandBar(state: CommandBarState, listener: CommandBarUi.Listener) {
    val drop = with(LocalDensity.current) { 24.dp.roundToPx() }
    Column(
        Modifier.fillMaxSize()
            .animateEnterExit(
                enter = fadeIn(tween(200, easing = EmphasizedDecelerate)) +
                    slideInVertically(tween(250, easing = EmphasizedDecelerate)) { drop },
                exit = fadeOut(tween(150, easing = EmphasizedAccelerate)),
            )
            .spaceTint(if (state.incognito) null else state.theme) { it.surface }
            .clickable(interactionSource = remember { MutableInteractionSource() }, indication = null) {}
            .windowInsetsPadding(WindowInsets.statusBars.union(WindowInsets.navigationBars).union(WindowInsets.ime))
    ) {
        Header(state, listener, floating = false)
        Results(state, listener, Modifier.fillMaxSize())
    }
}

/**
 * A wide window: the desktop's floating box (docs/design/command-bar.md), a panel in the space's
 * tint centered near the top of the page, over a dimmed page that closes it when tapped. It grows
 * with its results, down to the keyboard. It comes in from a little above at 96%, fading and
 * growing, while the page dims; it goes the other way, quicker.
 */
@Composable
private fun AnimatedVisibilityScope.FloatingCommandBar(state: CommandBarState, listener: CommandBarUi.Listener) {
    val drop = with(LocalDensity.current) { 16.dp.toPx() }
    // 0 closed, 1 open. The panel's fade, scale, rise, shadow and rounded clip are one layer:
    // faded on a layer of its own (animateEnterExit's fadeOut), its shadow showed square corners
    // under the rounded panel.
    val shown by transition.animateFloat(
        transitionSpec = {
            if (targetState == EnterExitState.Visible) tween(250, easing = EmphasizedDecelerate)
            else tween(150, easing = EmphasizedAccelerate)
        },
        label = "panel",
    ) { if (it == EnterExitState.Visible) 1f else 0f }
    Box(Modifier.fillMaxSize()) {
        Box(
            Modifier.fillMaxSize()
                .animateEnterExit(enter = fadeIn(tween(220)), exit = fadeOut(tween(150)))
                .background(Color.Black.copy(alpha = 0.32f))
                .clickable(interactionSource = remember { MutableInteractionSource() }, indication = null) {
                    listener.onDismiss()
                }
        )
        BoxWithConstraints(
            Modifier.fillMaxSize()
                .windowInsetsPadding(WindowInsets.statusBars.union(WindowInsets.navigationBars).union(WindowInsets.ime))
                .padding(horizontal = 24.dp, vertical = 32.dp),
            contentAlignment = Alignment.TopCenter,
        ) {
            val shape = RoundedCornerShape(28.dp)
            Column(
                Modifier.widthIn(max = 640.dp)
                    .fillMaxWidth()
                    .heightIn(max = maxHeight)
                    .graphicsLayer {
                        alpha = shown
                        scaleX = 0.96f + 0.04f * shown
                        scaleY = scaleX
                        translationY = -drop * (1f - shown)
                        transformOrigin = TransformOrigin(0.5f, 0f)
                        shadowElevation = 16.dp.toPx()
                        this.shape = shape
                        clip = true
                        // Faded as it draws, not through an offscreen copy: the shadow fades too.
                        compositingStrategy = CompositingStrategy.ModulateAlpha
                    }
                    .spaceTint(if (state.incognito) null else state.theme) { it.surfaceContainerLow }
                    // Taps in the panel stay in it.
                    .clickable(interactionSource = remember { MutableInteractionSource() }, indication = null) {}
            ) {
                Header(state, listener, floating = true)
                Results(state, listener, Modifier.weight(1f, fill = false))
            }
        }
    }
}

// The TextFieldValue overload of BasicTextField: the page's address starts all selected.
@Composable
private fun Header(state: CommandBarState, listener: CommandBarUi.Listener, floating: Boolean) {
    val focus = remember { FocusRequester() }
    val keyboard = LocalSoftwareKeyboardController.current
    // The page's address starts all selected, to type over.
    val field = remember { TextFieldState(state.text, TextRange(0, state.text.length)) }
    val text = field.text.toString()
    LaunchedEffect(Unit) {
        focus.requestFocus()
        keyboard?.show()
        snapshotFlow { field.text.toString() }.collect { if (it != state.text) listener.onTextChanged(it) }
    }
    Column(
        Modifier.fillMaxWidth().padding(start = if (floating) 12.dp else 16.dp, end = if (floating) 12.dp else 16.dp, top = if (floating) 12.dp else 8.dp, bottom = 8.dp),
        verticalArrangement = Arrangement.spacedBy(10.dp),
    ) {
        Row(verticalAlignment = Alignment.CenterVertically) {
            Row(
                Modifier.weight(1f)
                    .height(56.dp)
                    .clip(CircleShape)
                    .background(MaterialTheme.colorScheme.surfaceContainerHigh)
                    .padding(start = 4.dp, end = 12.dp),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.spacedBy(4.dp),
            ) {
                if (floating) {
                    // The panel closes by tapping outside it; the field's leading icon is search's.
                    Box(Modifier.size(48.dp), contentAlignment = Alignment.Center) {
                        Sym(R.drawable.compass_sym_search, 20f, MaterialTheme.colorScheme.onSurfaceVariant)
                    }
                } else {
                    IconButton(onClick = { listener.onDismiss() }) {
                        Sym(R.drawable.compass_sym_arrow_back, 20f, MaterialTheme.colorScheme.onSurface)
                    }
                }
                Box(Modifier.weight(1f)) {
                    if (text.isEmpty()) {
                        Text(stringResource(R.string.compass_bar_search_or_enter_address), style = MaterialTheme.typography.bodyLarge, color = MaterialTheme.colorScheme.onSurfaceVariant, maxLines = 1)
                    }
                    BasicTextField(
                        state = field,
                        lineLimits = TextFieldLineLimits.SingleLine,
                        textStyle = MaterialTheme.typography.bodyLarge.copy(color = MaterialTheme.colorScheme.onSurface),
                        cursorBrush = SolidColor(MaterialTheme.colorScheme.primary),
                        keyboardOptions =
                            KeyboardOptions(
                                capitalization = KeyboardCapitalization.None,
                                autoCorrectEnabled = false,
                                keyboardType = KeyboardType.Uri,
                                imeAction = ImeAction.Go,
                            ),
                        onKeyboardAction = { listener.onSubmit(field.text.toString()) },
                        modifier = Modifier.fillMaxWidth().focusRequester(focus),
                    )
                }
                if (text.isNotEmpty()) {
                    IconButton(onClick = { field.clearText() }) {
                        Sym(R.drawable.compass_sym_close, 20f, MaterialTheme.colorScheme.onSurfaceVariant)
                    }
                }
            }
        }
        Text(
            when {
                state.editing -> stringResource(R.string.compass_command_go_to)
                state.incognito -> stringResource(R.string.compass_command_new_incognito_tab)
                else ->
                    stringResource(
                        R.string.compass_command_new_tab_in,
                        state.spaceName.ifEmpty { stringResource(R.string.compass_command_this_space) },
                    )
            },
            style = MaterialTheme.typography.titleSmall,
            color = MaterialTheme.colorScheme.primary,
            modifier = Modifier.padding(start = 16.dp),
        )
    }
}

/**
 * Claude's answer to the question (Ask in the command bar): plain text as it streams, about six
 * lines then it scrolls; "Claude is answering…" until the first words, or why it failed; and
 * Continue in Chat.
 */
@Composable
private fun AnswerCard(state: CommandBarState, listener: CommandBarUi.Listener) {
    CardGroup(Modifier.padding(top = 4.dp)) {
        Column(Modifier.padding(16.dp), verticalArrangement = Arrangement.spacedBy(12.dp)) {
            Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                Sym(R.drawable.compass_sym_auto_awesome, 16f, MaterialTheme.colorScheme.primary)
                Text(
                    state.asked,
                    style = MaterialTheme.typography.titleSmall,
                    color = MaterialTheme.colorScheme.onSurface,
                    maxLines = 2,
                    overflow = TextOverflow.Ellipsis,
                )
            }
            when {
                state.answerError.isNotEmpty() && state.answer.isEmpty() ->
                    Text(state.answerError, style = MaterialTheme.typography.bodyMedium, color = MaterialTheme.colorScheme.error)
                state.answer.isEmpty() ->
                    Text(stringResource(R.string.compass_command_claude_answering), style = MaterialTheme.typography.bodyMedium, color = MaterialTheme.colorScheme.onSurfaceVariant)
                else ->
                    Text(
                        state.answer,
                        style = MaterialTheme.typography.bodyLarge,
                        color = MaterialTheme.colorScheme.onSurface,
                        modifier = Modifier.heightIn(max = 160.dp).verticalScroll(rememberScrollState()),
                    )
            }
            if (state.answerDone && state.answer.isNotEmpty()) {
                TextButton(onClick = { listener.onContinueInChat() }) { Text(stringResource(R.string.compass_command_continue_in_chat)) }
            }
        }
    }
}

@Composable
private fun Results(state: CommandBarState, listener: CommandBarUi.Listener, modifier: Modifier) {
    val text = state.text.trim()
    val searches = state.suggestions.withIndex().filter { it.value.isSearch && it.value.title != text }
    val pages = state.suggestions.withIndex().filter { !it.value.isSearch }
    LazyColumn(
        modifier,
        contentPadding = PaddingValues(start = 14.dp, end = 14.dp, bottom = if (state.wide) 14.dp else 24.dp),
        verticalArrangement = Arrangement.spacedBy(4.dp),
    ) {
        // Claude's answer replaces the results until the text changes.
        if (state.asked.isNotEmpty()) {
            item(key = "answer") { AnswerCard(state, listener) }
            return@LazyColumn
        }
        if (state.askOffered && text.isNotEmpty()) {
            item(key = "ask") {
                CardGroup(Modifier.padding(bottom = 8.dp)) {
                    CardRow(
                        state.askTitle,
                        subtitle = text,
                        trailing = { Sym(R.drawable.compass_sym_keyboard_return, 16f, MaterialTheme.colorScheme.onSurfaceVariant) },
                        onClick = { listener.onAsk() },
                    ) {
                        MenuIcon(R.drawable.compass_sym_auto_awesome)
                    }
                    if (state.aboutPageTitle.isNotEmpty()) {
                        Row(
                            Modifier.fillMaxWidth().padding(start = 72.dp, end = 16.dp, bottom = 8.dp),
                            verticalAlignment = Alignment.CenterVertically,
                        ) {
                            Text(
                                stringResource(R.string.compass_command_about_this_page, state.aboutPageTitle),
                                style = MaterialTheme.typography.bodyMedium,
                                color = MaterialTheme.colorScheme.onSurfaceVariant,
                                maxLines = 1,
                                overflow = TextOverflow.Ellipsis,
                                modifier = Modifier.weight(1f),
                            )
                            Switch(checked = state.aboutPage, onCheckedChange = { listener.onAboutPage(it) })
                        }
                    }
                }
            }
        }
        if (text.isNotEmpty()) {
            item(key = "typed") {
                CardGroup(Modifier.padding(bottom = 8.dp)) {
                    CardRow(
                        text.removePrefix("https://").removePrefix("http://").removePrefix("www."),
                        subtitle = stringResource(if (state.typedIsAddress) R.string.compass_command_open_address else R.string.compass_command_search_web),
                        trailing = { Sym(R.drawable.compass_sym_keyboard_return, 16f, MaterialTheme.colorScheme.onSurfaceVariant) },
                        onClick = { listener.onSubmit(text) },
                    ) {
                        MenuIcon(if (state.typedIsAddress) R.drawable.compass_sym_public else R.drawable.compass_sym_search)
                    }
                }
            }
        }
        if (state.entries.isNotEmpty()) {
            item(key = "entries") {
                CardSection(stringResource(if (text.isEmpty()) R.string.compass_command_today else R.string.compass_command_switch_to_tab)) {
                    state.entries.forEachIndexed { i, entry ->
                        CardRow(
                            entry.title.ifEmpty { entry.url },
                            subtitle =
                                if (entry.where == "Favorites") whereLabel(entry.where)
                                else stringResource(R.string.compass_command_entry_where, state.spaceName, whereLabel(entry.where)),
                            trailing = { Sym(R.drawable.compass_sym_arrow_forward, 16f, MaterialTheme.colorScheme.onSurfaceVariant) },
                            onClick = { listener.onEntryClicked(entry.id, entry.url) },
                        ) {
                            SiteTile(entry.url)
                        }
                    }
                }
            }
        }
        if (searches.isNotEmpty()) {
            item(key = "searches") {
                CardSection(stringResource(R.string.compass_command_search_suggestions)) {
                    searches.forEachIndexed { i, (index, suggestion) ->
                        CardRow(suggestion.title, onClick = { listener.onSuggestionClicked(index) }) {
                            MenuIcon(R.drawable.compass_sym_search)
                        }
                    }
                }
            }
        }
        if (pages.isNotEmpty()) {
            item(key = "pages") {
                CardSection(stringResource(if (text.isEmpty()) R.string.compass_command_recently_visited else R.string.compass_menu_history)) {
                    pages.forEachIndexed { i, (index, suggestion) ->
                        CardRow(
                            suggestion.title,
                            subtitle = suggestion.subtitle,
                            onClick = { listener.onSuggestionClicked(index) },
                        ) {
                            SiteTile(suggestion.url)
                        }
                    }
                }
            }
        }
        if (state.deviceTabs.isNotEmpty()) {
            item(key = "devices") {
                CardSection(stringResource(R.string.compass_command_tabs_on_other_devices)) {
                    state.deviceTabs.forEachIndexed { i, tab ->
                        CardRow(
                            tab.title.ifEmpty { tab.url },
                            subtitle = stringResource(R.string.compass_command_on_device, tab.device, tab.url.removePrefix("https://").removePrefix("www.")),
                            onClick = { listener.onDeviceTabClicked(tab.url) },
                        ) {
                            SiteTile(tab.url)
                        }
                    }
                }
            }
        }
    }
}

/** An entry's place for its subtitle: |where| is CompassBar's key ("Favorites", "Pinned", "Today"). */
@Composable
private fun whereLabel(where: String): String =
    when (where) {
        "Favorites" -> stringResource(R.string.compass_command_favorites)
        "Pinned" -> stringResource(R.string.compass_command_pinned)
        "Today" -> stringResource(R.string.compass_command_today)
        else -> where
    }
