// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

package it.cipi1965.compass.shell

import android.content.Context
import android.view.View
import androidx.activity.OnBackPressedDispatcherOwner
import androidx.activity.compose.BackHandler
import androidx.activity.setViewTreeOnBackPressedDispatcherOwner
import androidx.compose.animation.AnimatedContent
import androidx.compose.animation.core.tween
import androidx.compose.animation.fadeIn
import androidx.compose.animation.fadeOut
import androidx.compose.animation.slideInHorizontally
import androidx.compose.animation.slideOutHorizontally
import androidx.compose.animation.togetherWith
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.horizontalScroll
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.WindowInsets
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.imePadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.safeDrawing
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.layout.windowInsetsPadding
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.foundation.text.input.TextFieldLineLimits
import androidx.compose.foundation.text.input.TextFieldState
import androidx.compose.foundation.text.input.rememberTextFieldState
import androidx.compose.foundation.text.input.setTextAndPlaceCursorAtEnd
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.Button
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.FilledTonalButton
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.Switch
import androidx.compose.material3.SwitchDefaults
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.draw.shadow
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.platform.ComposeView
import androidx.compose.ui.platform.LocalFocusManager
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.heading
import androidx.compose.ui.semantics.selected
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.input.ImeAction
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.lifecycle.LifecycleOwner
import androidx.lifecycle.setViewTreeLifecycleOwner
import androidx.savedstate.SavedStateRegistryOwner
import androidx.savedstate.setViewTreeSavedStateRegistryOwner
import it.cipi1965.compass.R

/**
 * The first-run onboarding's card (docs/design/onboarding.md, "Android"): the desktop's
 * compass://welcome and iOS's OnboardingView in Compose, over the space's tint. Every step can be
 * skipped, and Skip setup under the card ends it.
 */
object OnboardingUi {
    interface Listener {
        /** A step came up: what it shows is read again. */
        fun onStepShown(step: Onboarding.Step)

        fun onChooseDefaultBrowser()

        fun onRenameSpace(name: String)

        /** A palette color, "" for grey. */
        fun onSetSpaceColor(hex: String)

        /** "symbol" and its name, or "" for none (Spaces.onSetSpaceIcon()). */
        fun onSetSpaceIcon(kind: String, value: String)

        fun onOpenSync()

        fun onOpenAi()

        fun onSetAdBlock(on: Boolean)

        /** The analytics switch (compass.analytics.enabled). */
        fun onSetAnalytics(on: Boolean)

        /** "See what's sent": the next ping, as JSON. */
        fun analyticsPreview(): String

        /** Start browsing, Skip setup or Back on the first step: done for good. */
        fun onFinish()
    }

    class State {
        var open by mutableStateOf(false)
        var step by mutableStateOf(Onboarding.Step.WELCOME)
        /** The window's space: the one the steps name and color. */
        var space by mutableStateOf<SidebarState.Space?>(null)
        var defaultBrowser by mutableStateOf(false)
        var syncOn by mutableStateOf(false)
        var adBlock by mutableStateOf(true)
        /** Analytics, off until the user turns it on. */
        var analytics by mutableStateOf(false)
        /**
         * The analytics step alone, once, for an install from before it: no Back, no Skip setup,
         * no "Step n of m", and Done.
         */
        var analyticsOnly by mutableStateOf(false)
    }

    @JvmStatic
    fun createView(
        context: Context,
        lifecycleOwner: LifecycleOwner,
        savedStateOwner: SavedStateRegistryOwner,
        backOwner: OnBackPressedDispatcherOwner,
        state: State,
        listener: Listener,
    ): View {
        val view = ComposeView(context)
        view.setViewTreeLifecycleOwner(lifecycleOwner)
        view.setViewTreeSavedStateRegistryOwner(savedStateOwner)
        view.setViewTreeOnBackPressedDispatcherOwner(backOwner)
        view.setContent { if (state.open) SpaceThemed(state.space?.theme) { OnboardingContent(state, listener) } }
        return view
    }
}

@Composable
private fun OnboardingContent(state: OnboardingUi.State, listener: OnboardingUi.Listener) {
    val space = state.space
    val accent = space?.theme?.accent ?: MaterialTheme.colorScheme.primary
    // Sync's and AI's screens opened: their Skip says Continue.
    var opened by remember { mutableStateOf(emptySet<Onboarding.Step>()) }
    var forward by remember { mutableStateOf(true) }
    // The space step's name field, applied when the step is left.
    val nameField = rememberTextFieldState()
    val name = nameField.text.toString()
    val focus = LocalFocusManager.current
    // The sidebar's snapshot can come after the card.
    LaunchedEffect(space?.id) {
        if (nameField.text.isEmpty()) nameField.setTextAndPlaceCursorAtEnd(space?.name.orEmpty())
    }

    fun applyName() {
        if (name.isNotBlank()) listener.onRenameSpace(name)
    }
    fun go(to: Onboarding.Step?, ahead: Boolean) {
        if (to == null) return
        if (state.step == Onboarding.Step.SPACE) applyName()
        focus.clearFocus()
        forward = ahead
        state.step = to
    }
    fun finish() {
        applyName()
        listener.onFinish()
    }
    // The analytics step showed; Skip setup before it shows it first, with Done, so the question
    // is never skipped (Onboarding.skipSetupShows()).
    var analyticsSeen by remember { mutableStateOf(false) }
    var skipping by remember { mutableStateOf(false) }
    val analyticsLast = state.analyticsOnly || skipping
    fun skipSetup() {
        val to = Onboarding.skipSetupShows(analyticsSeen)
        if (to == null) {
            finish()
        } else {
            skipping = true
            go(to, true)
        }
    }

    LaunchedEffect(state.step) {
        if (state.step == Onboarding.Step.ANALYTICS) analyticsSeen = true
        listener.onStepShown(state.step)
    }
    BackHandler {
        val previous = Onboarding.previous(state.step)
        if (analyticsLast || previous == null || state.step == Onboarding.Step.DONE) finish()
        else go(previous, false)
    }

    Box(
        Modifier.fillMaxSize()
            .spaceTint(space?.theme) { it.surface }
            // Touches stay on the card's screen, not the page under it.
            .clickable(interactionSource = null, indication = null) {}
            .windowInsetsPadding(WindowInsets.safeDrawing)
            .imePadding(),
        contentAlignment = Alignment.Center,
    ) {
        Column(
            Modifier.fillMaxWidth().verticalScroll(rememberScrollState()).padding(horizontal = 20.dp, vertical = 32.dp),
            horizontalAlignment = Alignment.CenterHorizontally,
        ) {
            val shape = RoundedCornerShape(28.dp)
            Column(
                Modifier.widthIn(max = 460.dp)
                    .fillMaxWidth()
                    .shadow(6.dp, shape)
                    .clip(shape)
                    .background(MaterialTheme.colorScheme.surfaceContainerLow)
                    .padding(24.dp),
                verticalArrangement = Arrangement.spacedBy(16.dp),
            ) {
                AnimatedContent(
                    targetState = state.step,
                    transitionSpec = {
                        val sign = if (forward) 1 else -1
                        (slideInHorizontally(tween(260)) { sign * it / 3 } + fadeIn(tween(260))) togetherWith
                            (slideOutHorizontally(tween(260)) { -sign * it / 3 } + fadeOut(tween(180)))
                    },
                    label = "step",
                ) { step ->
                    Column(verticalArrangement = Arrangement.spacedBy(14.dp)) {
                        when (step) {
                            Onboarding.Step.WELCOME ->
                                Header(step, R.drawable.compass_space_compass, R.string.compass_onboarding_welcome_title, R.string.compass_onboarding_welcome_text, accent)
                            Onboarding.Step.DEFAULT_BROWSER -> {
                                Header(step, R.drawable.compass_sym_open_in_browser, R.string.compass_onboarding_default_title, R.string.compass_onboarding_default_text, accent)
                                if (state.defaultBrowser) {
                                    Done(R.string.compass_onboarding_default_done)
                                } else {
                                    FilledTonalButton(onClick = listener::onChooseDefaultBrowser, colors = tonal(accent)) {
                                        Text(stringResource(R.string.compass_onboarding_default_button))
                                    }
                                }
                            }
                            Onboarding.Step.SPACE -> {
                                Header(step, R.drawable.compass_sym_stacks, R.string.compass_onboarding_space_title, R.string.compass_onboarding_space_text, accent)
                                if (space != null) SpaceEditor(space, nameField, accent, listener) { focus.clearFocus() }
                            }
                            Onboarding.Step.SYNC -> {
                                Header(step, R.drawable.compass_sym_sync, R.string.compass_onboarding_sync_title, R.string.compass_onboarding_sync_text, accent)
                                if (state.syncOn) {
                                    Done(R.string.compass_onboarding_sync_done)
                                } else {
                                    FilledTonalButton(colors = tonal(accent), onClick = {
                                        opened = opened + step
                                        listener.onOpenSync()
                                    }) { Text(stringResource(R.string.compass_onboarding_sync_button)) }
                                }
                            }
                            Onboarding.Step.AD_BLOCKING -> {
                                Header(step, R.drawable.compass_sym_shield, R.string.compass_onboarding_ad_block_title, R.string.compass_onboarding_ad_block_text, accent)
                                Row(
                                    Modifier.fillMaxWidth()
                                        .clip(RoundedCornerShape(12.dp))
                                        .clickable(role = Role.Switch) { listener.onSetAdBlock(!state.adBlock) }
                                        .padding(vertical = 6.dp),
                                    verticalAlignment = Alignment.CenterVertically,
                                ) {
                                    Text(
                                        stringResource(R.string.compass_onboarding_ad_block_toggle),
                                        Modifier.weight(1f),
                                        fontWeight = FontWeight.Medium,
                                    )
                                    Switch(
                                        checked = state.adBlock,
                                        onCheckedChange = null,
                                        colors = SwitchDefaults.colors(checkedTrackColor = accent),
                                    )
                                }
                            }
                            Onboarding.Step.ANALYTICS -> {
                                Header(
                                    step, R.drawable.compass_space_chart, R.string.compass_analytics_title,
                                    R.string.compass_analytics_text, accent, counted = !analyticsLast,
                                )
                                AnalyticsStep(state, listener, accent)
                            }
                            Onboarding.Step.AI -> {
                                Header(step, R.drawable.compass_sym_auto_awesome, R.string.compass_onboarding_ai_title, R.string.compass_onboarding_ai_text, accent)
                                FilledTonalButton(colors = tonal(accent), onClick = {
                                    opened = opened + step
                                    listener.onOpenAi()
                                }) { Text(stringResource(R.string.compass_onboarding_ai_button)) }
                            }
                            Onboarding.Step.DONE ->
                                Header(step, R.drawable.compass_sym_check_circle, R.string.compass_onboarding_done_title, R.string.compass_onboarding_done_text, accent)
                        }
                    }
                }
                Row(Modifier.fillMaxWidth().padding(top = 4.dp), verticalAlignment = Alignment.CenterVertically) {
                    val step = state.step
                    val previous = Onboarding.previous(step)
                    if (previous != null && step != Onboarding.Step.DONE && !analyticsLast) {
                        TextButton(onClick = { go(previous, false) }, colors = ButtonDefaults.textButtonColors(contentColor = accent)) { Text(stringResource(R.string.compass_onboarding_back)) }
                    }
                    Spacer(Modifier.weight(1f))
                    val primary = ButtonDefaults.buttonColors(containerColor = accent, contentColor = Color.White)
                    when {
                        analyticsLast ->
                            Button(onClick = ::finish, colors = primary) {
                                Text(stringResource(R.string.compass_done))
                            }
                        step == Onboarding.Step.WELCOME ->
                            Button(onClick = { go(Onboarding.next(step), true) }, colors = primary) {
                                Text(stringResource(R.string.compass_onboarding_start))
                            }
                        step == Onboarding.Step.DONE ->
                            Button(onClick = ::finish, colors = primary) {
                                Text(stringResource(R.string.compass_onboarding_done_button))
                            }
                        step.opensScreen && step !in opened && !(step == Onboarding.Step.SYNC && state.syncOn) ->
                            TextButton(onClick = { go(Onboarding.next(step), true) }, colors = ButtonDefaults.textButtonColors(contentColor = accent)) {
                                Text(stringResource(R.string.compass_onboarding_skip))
                            }
                        else ->
                            Button(onClick = { go(Onboarding.next(step), true) }, colors = primary) {
                                Text(stringResource(R.string.compass_onboarding_next))
                            }
                    }
                }
            }
            if (state.step != Onboarding.Step.DONE && !analyticsLast) {
                TextButton(onClick = ::skipSetup, Modifier.padding(top = 12.dp)) {
                    Text(
                        stringResource(R.string.compass_onboarding_skip_setup),
                        color = MaterialTheme.colorScheme.onSurfaceVariant,
                    )
                }
            }
        }
    }
}

/** The steps' own buttons (Make default, Set up…), in the space's color. */
@Composable
private fun tonal(accent: Color) =
    ButtonDefaults.filledTonalButtonColors(containerColor = accent.copy(alpha = 0.14f), contentColor = accent)

/** The step's glyph, "Step n of m" (unless not |counted|), heading and text. */
@Composable
private fun Header(step: Onboarding.Step, glyph: Int, title: Int, text: Int, accent: Color, counted: Boolean = true) {
    Column(verticalArrangement = Arrangement.spacedBy(10.dp)) {
        Box(
            Modifier.size(52.dp).clip(RoundedCornerShape(14.dp)).background(accent.copy(alpha = 0.14f)),
            contentAlignment = Alignment.Center,
        ) {
            Sym(glyph, 22f, accent)
        }
        Onboarding.position(step)?.takeIf { counted }?.let { (index, count) ->
            Text(
                stringResource(R.string.compass_onboarding_step_of, index, count),
                fontSize = 13.sp,
                fontWeight = FontWeight.Medium,
                color = MaterialTheme.colorScheme.onSurfaceVariant,
            )
        }
        Text(
            stringResource(title),
            Modifier.semantics { heading() },
            fontSize = 24.sp,
            fontWeight = FontWeight.Bold,
            lineHeight = 30.sp,
        )
        Text(stringResource(text), fontSize = 16.sp, lineHeight = 22.sp, color = MaterialTheme.colorScheme.onSurfaceVariant)
    }
}

/**
 * The analytics step: its switch (off until turned on), "See what's sent" unfolding the next ping
 * as it would be sent today, and where to change it later.
 */
@Composable
private fun AnalyticsStep(state: OnboardingUi.State, listener: OnboardingUi.Listener, accent: Color) {
    var preview by remember { mutableStateOf<String?>(null) }
    Column(verticalArrangement = Arrangement.spacedBy(8.dp)) {
        Row(
            Modifier.fillMaxWidth()
                .clip(RoundedCornerShape(12.dp))
                .clickable(role = Role.Switch) {
                    listener.onSetAnalytics(!state.analytics)
                    if (preview != null) preview = listener.analyticsPreview()
                }
                .padding(vertical = 6.dp),
            verticalAlignment = Alignment.CenterVertically,
        ) {
            Text(stringResource(R.string.compass_analytics_toggle), Modifier.weight(1f), fontWeight = FontWeight.Medium)
            Switch(
                checked = state.analytics,
                onCheckedChange = null,
                colors = SwitchDefaults.colors(checkedTrackColor = accent),
            )
        }
        TextButton(
            onClick = { preview = if (preview == null) listener.analyticsPreview() else null },
            colors = ButtonDefaults.textButtonColors(contentColor = accent),
        ) {
            Text(stringResource(R.string.compass_analytics_whats_sent))
        }
        preview?.let {
            Text(
                stringResource(R.string.compass_analytics_whats_sent_note),
                fontSize = 13.sp,
                color = MaterialTheme.colorScheme.onSurfaceVariant,
            )
            ReportJson(it)
        }
        Text(
            stringResource(R.string.compass_analytics_note),
            fontSize = 13.sp,
            color = MaterialTheme.colorScheme.onSurfaceVariant,
        )
    }
}

@Composable
private fun Done(text: Int) {
    Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(8.dp)) {
        Sym(R.drawable.compass_sym_check_circle, 16f, Color(0xFF34C759))
        Text(stringResource(text), fontWeight = FontWeight.Medium, color = Color(0xFF34C759))
    }
}

/** The space step: its name, a palette color and an icon, as the desktop's. */
@Composable
private fun SpaceEditor(
    space: SidebarState.Space,
    nameField: TextFieldState,
    accent: Color,
    listener: OnboardingUi.Listener,
    onDone: () -> Unit,
) {
    val name = nameField.text.toString()
    var choosingGlyph by remember { mutableStateOf(false) }
    Column(verticalArrangement = Arrangement.spacedBy(14.dp)) {
        Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(12.dp)) {
            Box(
                Modifier.size(44.dp).clip(RoundedCornerShape(12.dp)).background(accent),
                contentAlignment = Alignment.Center,
            ) {
                SpaceGlyph(space.emoji, space.symbol, name.ifBlank { space.name }, Color.White, 20.dp)
            }
            OutlinedTextField(
                state = nameField,
                modifier = Modifier.weight(1f),
                lineLimits = TextFieldLineLimits.SingleLine,
                label = { Text(stringResource(R.string.compass_onboarding_space_name)) },
                keyboardOptions = KeyboardOptions(imeAction = ImeAction.Done),
                onKeyboardAction = {
                    if (name.isNotBlank()) listener.onRenameSpace(name)
                    onDone()
                },
            )
        }
        val colorLabel = stringResource(R.string.compass_onboarding_space_color)
        Row(Modifier.fillMaxWidth().semantics { contentDescription = colorLabel }, horizontalArrangement = Arrangement.SpaceBetween) {
            SpaceTheme.PALETTE.forEachIndexed { i, hex ->
                val selected = space.theme.palette == hex
                val label = stringResource(SpaceTheme.PALETTE_NAMES[i])
                val fill = Rgb.parse(hex)?.color ?: CompassStyle.greyAccent
                Box(
                    Modifier.size(40.dp)
                        .clip(CircleShape)
                        .clickable(role = Role.RadioButton) { listener.onSetSpaceColor(hex) }
                        .semantics {
                            contentDescription = label
                            this.selected = selected
                        },
                    contentAlignment = Alignment.Center,
                ) {
                    Box(
                        Modifier.size(34.dp)
                            .border(2.dp, if (selected) MaterialTheme.colorScheme.onSurface else Color.Transparent, CircleShape)
                            .padding(4.dp)
                            .clip(CircleShape)
                            .background(fill)
                    )
                }
            }
        }
        val iconLabel = stringResource(R.string.compass_onboarding_space_icon)
        Row(
            Modifier.fillMaxWidth().horizontalScroll(rememberScrollState()).semantics { contentDescription = iconLabel },
            horizontalArrangement = Arrangement.spacedBy(6.dp),
        ) {
            val none = space.emoji.isEmpty() && space.symbol.isEmpty()
            IconChoice(stringResource(R.string.compass_space_icon_none), none, accent, { listener.onSetSpaceIcon("", "") }) {
                SpaceGlyph("", "", name.ifBlank { space.name }, if (none) Color.White else MaterialTheme.colorScheme.onSurface, 17.dp)
            }
            for (symbol in SpaceGlyphSearch.QUICK) {
                val selected = space.emoji.isEmpty() && space.symbol == symbol.name
                IconChoice(symbol.label, selected, accent, { listener.onSetSpaceIcon("symbol", symbol.name) }) {
                    Sym(symbol.icon, 15f, if (selected) Color.White else MaterialTheme.colorScheme.onSurface)
                }
            }
            // The glyph button: the space's glyph when it isn't a quick one; it opens the picker.
            val glyph = if (space.emoji.isEmpty()) SpaceSymbols.find(space.symbol) else null
            val other = glyph?.takeIf { g -> SpaceGlyphSearch.QUICK.none { it.name == g.name } }
            val glyphsLabel = stringResource(R.string.compass_space_glyph_button)
            IconChoice(other?.let { "$glyphsLabel, ${it.label}" } ?: glyphsLabel, other != null, accent, { choosingGlyph = true }) {
                Sym(
                    other?.icon ?: R.drawable.compass_space_widget,
                    15f,
                    if (other != null) Color.White else MaterialTheme.colorScheme.onSurface,
                )
            }
        }
        SpaceGlyphPickerSheet(
            choosingGlyph,
            selected = if (space.emoji.isEmpty()) space.symbol else "",
            accent = accent,
            onPick = {
                listener.onSetSpaceIcon("symbol", it)
                choosingGlyph = false
            },
            onDismiss = { choosingGlyph = false },
        )
    }
}

@Composable
private fun IconChoice(label: String, selected: Boolean, accent: Color, onClick: () -> Unit, content: @Composable () -> Unit) {
    Box(
        Modifier.size(44.dp)
            .clip(RoundedCornerShape(12.dp))
            .background(if (selected) accent else MaterialTheme.colorScheme.onSurface.copy(alpha = 0.06f))
            .clickable(role = Role.RadioButton, onClick = onClick)
            .semantics {
                contentDescription = label
                this.selected = selected
            },
        contentAlignment = Alignment.Center,
    ) {
        content()
    }
}
