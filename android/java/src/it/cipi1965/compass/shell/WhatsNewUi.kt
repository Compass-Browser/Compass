// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

package it.cipi1965.compass.shell

import android.content.Context
import android.view.View
import androidx.activity.OnBackPressedDispatcherOwner
import androidx.activity.compose.BackHandler
import androidx.activity.setViewTreeOnBackPressedDispatcherOwner
import androidx.compose.animation.core.Animatable
import androidx.compose.animation.core.LinearEasing
import androidx.compose.animation.core.RepeatMode
import androidx.compose.animation.core.animateFloat
import androidx.compose.animation.core.infiniteRepeatable
import androidx.compose.animation.core.rememberInfiniteTransition
import androidx.compose.animation.core.tween
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.gestures.awaitEachGesture
import androidx.compose.foundation.gestures.awaitFirstDown
import androidx.compose.foundation.horizontalScroll
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.isSystemInDarkTheme
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.WindowInsets
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.safeDrawing
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.layout.windowInsetsPadding
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.rememberLazyListState
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.Button
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableFloatStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.setValue
import androidx.compose.runtime.snapshotFlow
import androidx.compose.runtime.withFrameNanos
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.draw.drawBehind
import androidx.compose.ui.draw.rotate
import androidx.compose.ui.draw.scale
import androidx.compose.ui.draw.shadow
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.Path
import androidx.compose.ui.graphics.PathEffect
import androidx.compose.ui.graphics.StrokeCap
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.graphics.drawscope.rotate
import androidx.compose.ui.graphics.drawscope.withTransform
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.platform.ComposeView
import androidx.compose.ui.platform.LocalConfiguration
import androidx.compose.ui.res.pluralStringResource
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.SpanStyle
import androidx.compose.ui.text.buildAnnotatedString
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontStyle
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.withStyle
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.lifecycle.LifecycleOwner
import androidx.lifecycle.setViewTreeLifecycleOwner
import androidx.savedstate.SavedStateRegistryOwner
import androidx.savedstate.setViewTreeSavedStateRegistryOwner
import it.cipi1965.compass.R
import java.text.SimpleDateFormat
import java.util.Locale
import java.util.TimeZone
import kotlin.math.abs
import kotlin.math.atan2
import kotlin.math.cos
import kotlin.math.exp
import kotlin.math.max
import kotlin.math.min
import kotlin.math.sin
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.collectLatest
import kotlinx.coroutines.launch

/**
 * The What's New screen (docs/design/whats-new.md, "Android"): the desktop's compass://whats-new
 * and iOS's sheet in Compose. A header with a drifting aurora, the desktop's drawing compass, the
 * newest lead and the counts; the route from the version the user had to this one; this
 * release's items as cards; the releases in between; the changelog's link (a Compass tab).
 */
object WhatsNewUi {
    enum class Phase {
        LOADING,
        FAILED,
        LOADED,
    }

    interface Listener {
        fun onDismiss()

        fun onRetry()

        /** Full Changelog: the changelog in a new Compass tab. */
        fun onOpenChangelog()
    }

    class State {
        var open by mutableStateOf(false)
        var phase by mutableStateOf(Phase.LOADING)
        /** Newest first; the first is this release. */
        var releases by mutableStateOf<List<WhatsNew.Release>>(emptyList())
        /** The version the user had: the route's start; null without an update. */
        var seen by mutableStateOf<String?>(null)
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
        view.setContent {
            CompassTheme(dark = isSystemInDarkTheme()) { if (state.open) WhatsNewScreenContent(state, listener) }
        }
        return view
    }

    /** "30 Nov 2026" (or without the year) from an ISO date; "" if it isn't one. */
    @JvmStatic
    fun formatDay(isoDate: String, withYear: Boolean, locale: Locale = Locale.getDefault()): String {
        val parse = SimpleDateFormat("yyyy-MM-dd", Locale.ROOT).apply { timeZone = TimeZone.getTimeZone("UTC") }
        val date =
            try {
                parse.parse(isoDate)
            } catch (e: Exception) {
                null
            } ?: return ""
        // ICU's skeletons give each language its own order ("Nov 28, 2026", "28 nov 2026").
        val format = android.icu.text.DateFormat.getInstanceForSkeleton(if (withYear) "dMMMy" else "dMMM", locale)
        format.timeZone = android.icu.util.TimeZone.getTimeZone("UTC")
        return format.format(date)
    }

    /** The ISO date a version stands for: 20261128.2053 is 2026-11-28. */
    @JvmStatic
    fun dateOf(version: String): String =
        if (WhatsNew.isCompassVersion(version)) "${version.substring(0, 4)}-${version.substring(4, 6)}-${version.substring(6, 8)}"
        else ""
}

// The tints of the cards' glyphs: the same glyph, the same tint.
private val TINTS =
    listOf(
        Color(0xFFFF9500), Color(0xFFFF2D55), Color(0xFFAF52DE), Color(0xFF007AFF), Color(0xFF30B0C7),
        Color(0xFF34C759), Color(0xFF5856D6), Color(0xFF00C7BE), Color(0xFFFF3B30), Color(0xFF32ADE6),
    )

private fun tintOf(glyph: String): Color = TINTS[glyph.sumOf { it.code } % TINTS.size]

private val SERIF_ITALIC = FontFamily.Serif

@Composable
private fun WhatsNewScreenContent(state: WhatsNewUi.State, listener: WhatsNewUi.Listener) {
    BackHandler { listener.onDismiss() }
    Box(
        Modifier.fillMaxSize()
            .background(MaterialTheme.colorScheme.surface)
            .clickable(interactionSource = remember { MutableInteractionSource() }, indication = null) {}
    ) {
        Aurora(Modifier.fillMaxSize())
        Column(Modifier.fillMaxSize().windowInsetsPadding(WindowInsets.safeDrawing)) {
            Row(
                Modifier.fillMaxWidth().height(64.dp).padding(horizontal = 4.dp),
                verticalAlignment = Alignment.CenterVertically,
            ) {
                Box(
                    Modifier.size(48.dp).clip(CircleShape).clickable { listener.onDismiss() },
                    contentAlignment = Alignment.Center,
                ) {
                    Sym(R.drawable.compass_sym_arrow_back, 20f)
                }
                Text(
                    stringResource(R.string.compass_whats_new),
                    style = MaterialTheme.typography.titleLarge,
                    modifier = Modifier.padding(start = 4.dp).weight(1f),
                )
            }
            when (state.phase) {
                WhatsNewUi.Phase.LOADING ->
                    Column(
                        Modifier.fillMaxSize(),
                        verticalArrangement = Arrangement.Center,
                        horizontalAlignment = Alignment.CenterHorizontally,
                    ) {
                        CircularProgressIndicator()
                        Text(
                            stringResource(R.string.compass_whats_new_loading),
                            color = MaterialTheme.colorScheme.onSurfaceVariant,
                            modifier = Modifier.padding(top = 12.dp),
                        )
                    }
                WhatsNewUi.Phase.FAILED ->
                    Column(
                        Modifier.fillMaxSize().padding(32.dp),
                        verticalArrangement = Arrangement.Center,
                        horizontalAlignment = Alignment.CenterHorizontally,
                    ) {
                        Text(stringResource(R.string.compass_whats_new_title), style = MaterialTheme.typography.titleLarge)
                        Text(
                            stringResource(R.string.compass_whats_new_failed),
                            color = MaterialTheme.colorScheme.onSurfaceVariant,
                            modifier = Modifier.padding(vertical = 12.dp),
                        )
                        Button(onClick = { listener.onRetry() }) { Text(stringResource(R.string.compass_retry)) }
                    }
                WhatsNewUi.Phase.LOADED -> Page(state, listener)
            }
        }
    }
}

@Composable
private fun Page(state: WhatsNewUi.State, listener: WhatsNewUi.Listener) {
    val releases = state.releases
    val list = rememberLazyListState()
    val scope = rememberCoroutineScope()
    // The list's items: header, route, this release, the heading, each earlier release, footer.
    val routeShown = state.seen != null
    val firstEarlier = 2 + (if (routeShown) 1 else 0)
    LazyColumn(
        Modifier.fillMaxSize(),
        state = list,
        contentPadding = PaddingValues(start = 16.dp, end = 16.dp, bottom = 32.dp),
        verticalArrangement = Arrangement.spacedBy(24.dp),
    ) {
        item { Header(state) }
        if (routeShown) {
            item {
                Route(state.seen!!, releases) { version ->
                    val index = releases.indexOfFirst { it.version == version }
                    val target = if (index <= 0) 1 + (if (routeShown) 1 else 0) else firstEarlier + index
                    scope.launch { list.animateScrollToItem(target) }
                }
            }
        }
        item { ThisRelease(releases.first()) }
        if (releases.size > 1) {
            item {
                Text(
                    stringResource(R.string.compass_whats_new_earlier),
                    style = MaterialTheme.typography.titleMedium,
                    fontWeight = FontWeight.SemiBold,
                )
            }
            for (release in releases.drop(1)) item(key = release.version) { EarlierRelease(release) }
        }
        item { Footer(listener) }
    }
}

// Header ------------------------------------------------------------------------------------------

@Composable
private fun Header(state: WhatsNewUi.State) {
    val releases = state.releases
    val lead = WhatsNew.newestWithLead(releases)?.lead
    val accent = MaterialTheme.colorScheme.primary
    Column(verticalArrangement = Arrangement.spacedBy(14.dp)) {
        DrawingCompass(Modifier.fillMaxWidth().height(200.dp))
        Text(
            stringResource(if (state.seen != null) R.string.compass_whats_new_updated else R.string.compass_whats_new_title)
                .uppercase(Locale.getDefault()),
            style = MaterialTheme.typography.labelMedium,
            fontWeight = FontWeight.SemiBold,
            color = accent,
        )
        Text(
            lead ?: stringResource(R.string.compass_whats_new_title),
            style =
                MaterialTheme.typography.headlineMedium.copy(
                    fontFamily = SERIF_ITALIC,
                    fontStyle = FontStyle.Italic,
                    fontSize = 32.sp,
                    lineHeight = 38.sp,
                    brush = Brush.linearGradient(listOf(MaterialTheme.colorScheme.onSurface, accent)),
                ),
        )
        Row(horizontalArrangement = Arrangement.spacedBy(22.dp), verticalAlignment = Alignment.Bottom) {
            if (releases.size > 1) {
                Stat(pluralStringResource(R.plurals.compass_whats_new_releases, releases.size, releases.size), releases.size)
            }
            val things = WhatsNew.itemCount(releases)
            Stat(pluralStringResource(R.plurals.compass_whats_new_things, things, things), things)
        }
    }
}

/** "12 new things", the number in big serif numerals. */
@Composable
private fun Stat(text: String, number: Int) {
    val digits = number.toString()
    val at = text.indexOf(digits)
    val muted = MaterialTheme.colorScheme.onSurfaceVariant
    val ink = MaterialTheme.colorScheme.onSurface
    Text(
        buildAnnotatedString {
            if (at < 0) {
                withStyle(SpanStyle(color = muted)) { append(text) }
                return@buildAnnotatedString
            }
            withStyle(SpanStyle(color = muted)) { append(text.substring(0, at)) }
            withStyle(SpanStyle(color = ink, fontFamily = FontFamily.Serif, fontSize = 40.sp)) { append(digits) }
            withStyle(SpanStyle(color = muted)) { append(text.substring(at + digits.length)) }
        },
        style = MaterialTheme.typography.bodyMedium,
    )
}

// The release's version, channel and date.
@Composable
private fun ReleaseMeta(release: WhatsNew.Release) {
    val muted = MaterialTheme.colorScheme.onSurfaceVariant
    val accent = MaterialTheme.colorScheme.primary
    Row(horizontalArrangement = Arrangement.spacedBy(6.dp), verticalAlignment = Alignment.CenterVertically) {
        Text(release.version, style = MaterialTheme.typography.labelMedium, color = muted)
        if (release.channel.isNotEmpty()) {
            // The notes' own word, as the changelog shows it (the notes are English everywhere).
            Text(
                release.channel.replaceFirstChar { it.uppercase(Locale.ROOT) },
                style = MaterialTheme.typography.labelSmall,
                fontWeight = FontWeight.SemiBold,
                color = accent,
                modifier =
                    Modifier.clip(CircleShape).background(accent.copy(alpha = 0.15f)).padding(horizontal = 6.dp, vertical = 2.dp),
            )
        }
        val day = WhatsNewUi.formatDay(release.date, withYear = true)
        if (day.isNotEmpty()) Text(day, style = MaterialTheme.typography.labelMedium, color = muted)
    }
}

// This release ------------------------------------------------------------------------------------

@Composable
private fun ThisRelease(release: WhatsNew.Release) {
    val titled = release.titled
    Column(verticalArrangement = Arrangement.spacedBy(12.dp)) {
        Column(verticalArrangement = Arrangement.spacedBy(4.dp)) {
            Text(
                stringResource(R.string.compass_whats_new_this_release),
                style = MaterialTheme.typography.titleMedium,
                fontWeight = FontWeight.SemiBold,
            )
            ReleaseMeta(release)
        }
        titled.firstOrNull()?.let { Card(it, 0, big = true, modifier = Modifier.fillMaxWidth()) }
        val wide = LocalConfiguration.current.screenWidthDp >= 600
        for (row in titled.drop(1).withIndex().chunked(if (wide) 3 else 2)) {
            Row(horizontalArrangement = Arrangement.spacedBy(12.dp)) {
                for ((i, item) in row) Card(item, i + 1, big = false, modifier = Modifier.weight(1f))
                repeat((if (wide) 3 else 2) - row.size) { Spacer(Modifier.weight(1f)) }
            }
        }
        Untitled(release.untitled)
    }
}

/**
 * A titled item: a picture (its glyph on a tinted pattern, bouncing now and then), then the
 * glyph beside the title, then the text. The first is the big one, its glyph huge and turned, its
 * title in the serif.
 */
@Composable
private fun Card(item: WhatsNew.Item, index: Int, big: Boolean, modifier: Modifier) {
    val tint = tintOf(item.glyph)
    val bounce = remember { Animatable(1f) }
    LaunchedEffect(Unit) {
        delay(400L + 250L * index)
        while (true) {
            bounce.animateTo(1.18f, tween(160))
            bounce.animateTo(1f, tween(320))
            delay(4000)
        }
    }
    Column(
        modifier
            .clip(RoundedCornerShape(18.dp))
            .background(MaterialTheme.colorScheme.surfaceContainerLow.copy(alpha = 0.9f))
            .border(1.dp, tint.copy(alpha = 0.18f), RoundedCornerShape(18.dp))
    ) {
        Box(
            Modifier.fillMaxWidth().height(if (big) 150.dp else 92.dp).background(tint.copy(alpha = 0.14f)),
            contentAlignment = Alignment.Center,
        ) {
            Pattern(index % 5, tint.copy(alpha = 0.35f), Modifier.fillMaxSize())
            Sym(
                WhatsNew.symbol(item.glyph),
                if (big) 64f else 34f,
                tint,
                Modifier.rotate(if (big) -12f else 0f).scale(bounce.value),
            )
        }
        Column(Modifier.padding(12.dp), verticalArrangement = Arrangement.spacedBy(6.dp)) {
            Row(horizontalArrangement = Arrangement.spacedBy(6.dp), verticalAlignment = Alignment.CenterVertically) {
                Sym(WhatsNew.symbol(item.glyph), if (big) 17f else 13f, tint)
                Text(
                    item.title,
                    style =
                        if (big) MaterialTheme.typography.titleLarge.copy(fontFamily = FontFamily.Serif, fontWeight = FontWeight.SemiBold)
                        else MaterialTheme.typography.titleSmall,
                )
            }
            Text(
                item.text,
                style = if (big) MaterialTheme.typography.bodyMedium else MaterialTheme.typography.bodySmall,
                color = MaterialTheme.colorScheme.onSurfaceVariant,
            )
        }
    }
}

/** The card picture's background: dots, a grid, diagonals, rings or crosses. */
@Composable
private fun Pattern(kind: Int, color: Color, modifier: Modifier) {
    Canvas(modifier) {
        val step = 14.dp.toPx()
        val line = 0.8.dp.toPx()
        when (kind) {
            0 -> {
                var x = step / 2
                while (x < size.width) {
                    var y = step / 2
                    while (y < size.height) {
                        drawCircle(color, 1.2.dp.toPx(), Offset(x, y))
                        y += step
                    }
                    x += step
                }
            }
            1 -> {
                var x = 0f
                while (x < size.width) {
                    drawLine(color, Offset(x, 0f), Offset(x, size.height), line)
                    x += step * 1.5f
                }
                var y = 0f
                while (y < size.height) {
                    drawLine(color, Offset(0f, y), Offset(size.width, y), line)
                    y += step * 1.5f
                }
            }
            2 -> {
                var x = -size.height
                while (x < size.width) {
                    drawLine(color, Offset(x, size.height), Offset(x + size.height, 0f), line)
                    x += step
                }
            }
            3 -> {
                val center = Offset(size.width * 0.8f, size.height * 0.2f)
                var r = step
                while (r < max(size.width, size.height) * 1.2f) {
                    drawCircle(color, r, center, style = Stroke(line))
                    r += step
                }
            }
            else -> {
                val arm = 3.dp.toPx()
                var x = step
                while (x < size.width) {
                    var y = step
                    while (y < size.height) {
                        drawLine(color, Offset(x - arm, y), Offset(x + arm, y), line)
                        drawLine(color, Offset(x, y - arm), Offset(x, y + arm), line)
                        y += step * 2
                    }
                    x += step * 2
                }
            }
        }
    }
}

/** The items without a title (fixes, footnotes), as a list. */
@Composable
private fun Untitled(items: List<WhatsNew.Item>) {
    if (items.isEmpty()) return
    Column(verticalArrangement = Arrangement.spacedBy(8.dp)) {
        for (item in items) {
            Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                Sym(WhatsNew.symbol(item.glyph), 13f, MaterialTheme.colorScheme.onSurfaceVariant, Modifier.padding(top = 2.dp))
                Text(item.text, style = MaterialTheme.typography.bodyMedium)
            }
        }
    }
}

// Earlier releases --------------------------------------------------------------------------------

@Composable
private fun EarlierRelease(release: WhatsNew.Release) {
    // Fading up as it comes in.
    val shown = remember { Animatable(0f) }
    LaunchedEffect(Unit) { shown.animateTo(1f, tween(450)) }
    Column(
        Modifier.fillMaxWidth()
            .padding(top = ((1 - shown.value) * 24).dp)
            .clip(RoundedCornerShape(16.dp))
            .background(MaterialTheme.colorScheme.surfaceContainerLow.copy(alpha = 0.9f * shown.value + 0.0f))
            .padding(14.dp),
        verticalArrangement = Arrangement.spacedBy(8.dp),
    ) {
        ReleaseMeta(release)
        if (release.lead.isNotEmpty()) {
            Text(
                release.lead,
                style = MaterialTheme.typography.titleLarge.copy(fontFamily = SERIF_ITALIC, fontStyle = FontStyle.Italic),
            )
        }
        val muted = MaterialTheme.colorScheme.onSurfaceVariant
        for (item in release.titled) {
            Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                Sym(WhatsNew.symbol(item.glyph), 13f, tintOf(item.glyph), Modifier.padding(top = 2.dp))
                Text(
                    buildAnnotatedString {
                        withStyle(SpanStyle(fontWeight = FontWeight.SemiBold)) { append(item.title) }
                        append(" ")
                        withStyle(SpanStyle(color = muted)) { append(item.text) }
                    },
                    style = MaterialTheme.typography.bodyMedium,
                )
            }
        }
        Untitled(release.untitled)
    }
}

// Footer ------------------------------------------------------------------------------------------

@Composable
private fun Footer(listener: WhatsNewUi.Listener) {
    val muted = MaterialTheme.colorScheme.onSurfaceVariant
    Column(verticalArrangement = Arrangement.spacedBy(4.dp)) {
        Text(stringResource(R.string.compass_whats_new_changelog_text), style = MaterialTheme.typography.bodySmall, color = muted)
        if (Locale.getDefault().language != "en") {
            Text(stringResource(R.string.compass_whats_new_english_only), style = MaterialTheme.typography.bodySmall, color = muted)
        }
        // In Compass, as a new tab, whatever the default browser.
        TextButton(onClick = { listener.onOpenChangelog() }, contentPadding = PaddingValues(0.dp)) {
            Text(stringResource(R.string.compass_whats_new_changelog_link), fontWeight = FontWeight.SemiBold)
            Sym(R.drawable.compass_sym_open_in_new, 13f, MaterialTheme.colorScheme.primary, Modifier.padding(start = 4.dp))
        }
    }
}

// Route -------------------------------------------------------------------------------------------

/**
 * The version the user had ("You were here"), each release since, and this one ("You're here"),
 * as pins on a line that draws itself; it starts scrolled to its end, and a pin scrolls to its
 * release.
 */
@Composable
private fun Route(seen: String, releases: List<WhatsNew.Release>, show: (String) -> Unit) {
    val scroll = rememberScrollState()
    LaunchedEffect(scroll.maxValue) { scroll.scrollTo(scroll.maxValue) }
    val drawn = remember { Animatable(0f) }
    LaunchedEffect(Unit) {
        delay(200)
        drawn.animateTo(1f, tween(1200))
    }
    val accent = MaterialTheme.colorScheme.primary
    val muted = MaterialTheme.colorScheme.onSurfaceVariant
    val surface = MaterialTheme.colorScheme.surface
    val stops = listOf(seen) + releases.reversed().map { it.version }
    val pinWidth = 84.dp
    Row(
        Modifier.horizontalScroll(scroll).padding(vertical = 4.dp).drawBehind {
            val y = 28.dp.toPx()
            val start = pinWidth.toPx() / 2
            val end = size.width - pinWidth.toPx() / 2
            drawLine(
                accent.copy(alpha = 0.5f),
                Offset(start, y),
                Offset(start + (end - start) * drawn.value, y),
                2.dp.toPx(),
                StrokeCap.Round,
                PathEffect.dashPathEffect(floatArrayOf(4.dp.toPx(), 5.dp.toPx())),
            )
        }
    ) {
        for ((i, version) in stops.withIndex()) {
            val first = i == 0
            val last = i == stops.size - 1
            Column(
                Modifier.width(pinWidth).clickable(enabled = !first) { show(version) },
                horizontalAlignment = Alignment.CenterHorizontally,
            ) {
                Text(
                    when {
                        first -> stringResource(R.string.compass_whats_new_route_from)
                        last -> stringResource(R.string.compass_whats_new_route_to)
                        else -> ""
                    },
                    style = MaterialTheme.typography.labelSmall,
                    fontWeight = FontWeight.SemiBold,
                    color = if (last) accent else muted,
                    maxLines = 1,
                    modifier = Modifier.height(16.dp),
                )
                Box(Modifier.height(20.dp), contentAlignment = Alignment.Center) {
                    val dot = if (last) 16.dp else 12.dp
                    Box(
                        Modifier.size(dot)
                            .clip(CircleShape)
                            .background(if (last) accent else surface)
                            .border(2.dp, accent, CircleShape)
                    )
                }
                Text(
                    WhatsNewUi.formatDay(WhatsNewUi.dateOf(version), withYear = false),
                    style = MaterialTheme.typography.labelSmall,
                    color = muted,
                )
            }
        }
    }
}

// Aurora ------------------------------------------------------------------------------------------

/** Three blurred lights, in the accent, blue and violet, drifting slowly. */
@Composable
private fun Aurora(modifier: Modifier) {
    val accent = MaterialTheme.colorScheme.primary
    val time by
        rememberInfiniteTransition(label = "aurora")
            .animateFloat(0f, 1000f, infiniteRepeatable(tween(1_000_000, easing = LinearEasing), RepeatMode.Restart), label = "t")
    val strength = if (isSystemInDarkTheme()) 0.35f else 0.3f
    Canvas(modifier) {
        val w = size.width
        val t = time.toDouble()
        fun light(color: Color, radius: Float, x: Float, y: Float) {
            drawCircle(
                Brush.radialGradient(listOf(color.copy(alpha = strength), Color.Transparent), Offset(x, y), radius),
                radius,
                Offset(x, y),
            )
        }
        val dp = density
        light(accent, w * 0.75f, w * (0.2f + 0.08f * sin(t / 7).toFloat()), (40 + 30 * cos(t / 9)).toFloat() * dp)
        light(Color(0xFF3B82F6), w * 0.65f, w * (0.85f + 0.1f * cos(t / 8).toFloat()), (90 + 40 * sin(t / 6)).toFloat() * dp)
        light(Color(0xFF8B5CF6), w * 0.6f, w * (0.5f + 0.15f * sin(t / 11).toFloat()), (220 + 30 * cos(t / 7)).toFloat() * dp)
    }
}

// Drawing compass ---------------------------------------------------------------------------------

// The desktop's (resources/sidebar/whats_new: the .drafter SVG, its CSS, app.ts), in the same
// 200 by 200 picture. Angles are degrees clockwise from up: the arc starts at 9 o'clock and the
// arm rests at 3, so at rest it has drawn the half circle above.
private const val ARC_START = -90f
private const val ARM_REST = 90f
private const val ARC_RADIUS = 62f
// How quickly the arm closes on where it's going (ms to cover ~63%), as app.ts.
private const val ARM_EASE_MS = 260f

/**
 * On a glass disc the compass swings round its point and its pencil draws the half circle above
 * in the accent once the notes are in. A finger on it is the desktop's pointer: the arm follows
 * it, the short way round, drawing on or taking back the arc; let go, it swings back.
 */
@Composable
private fun DrawingCompass(modifier: Modifier) {
    var arm by remember { mutableFloatStateOf(ARC_START) }
    var target by remember { mutableFloatStateOf(ARC_START) }
    // Sends the arm to |angle|, no further than a full turn from the arc's start.
    fun aimAt(angle: Float) {
        target = min(max(angle, ARC_START - 359f), ARC_START + 359f)
    }
    LaunchedEffect(Unit) {
        snapshotFlow { target }
            .collectLatest { goal ->
                var last = -1L
                while (abs(goal - arm) >= 0.05f) {
                    withFrameNanos { now ->
                        val dt = if (last < 0) 16f else (now - last) / 1_000_000f
                        last = now
                        arm += (goal - arm) * (1 - exp(-dt / ARM_EASE_MS))
                    }
                }
                arm = goal
            }
    }
    LaunchedEffect(Unit) {
        delay(250)
        aimAt(ARM_REST)
    }
    val accent = MaterialTheme.colorScheme.primary
    val surface = MaterialTheme.colorScheme.surface
    val line = MaterialTheme.colorScheme.outlineVariant
    val muted = MaterialTheme.colorScheme.onSurfaceVariant
    val text = MaterialTheme.colorScheme.onSurface
    Box(modifier, contentAlignment = Alignment.Center) {
        Canvas(
            Modifier.size(200.dp)
                .shadow(24.dp, CircleShape, clip = false, ambientColor = Color.Black.copy(alpha = 0.2f), spotColor = Color.Black.copy(alpha = 0.2f))
                .pointerInput(Unit) {
                    // Toward the finger, the short way round; let go, back to rest.
                    fun aim(at: Offset) {
                        val x = at.x - size.width / 2f
                        val y = at.y - size.height / 2f
                        if (x * x + y * y < 16f) return
                        val angle = Math.toDegrees(atan2(x.toDouble(), (-y).toDouble())).toFloat()
                        val turn = (((angle - target) % 360f) + 540f) % 360f - 180f
                        aimAt(target + turn)
                    }
                    awaitEachGesture {
                        val down = awaitFirstDown()
                        aim(down.position)
                        while (true) {
                            val event = awaitPointerEvent()
                            val change = event.changes.firstOrNull { it.id == down.id } ?: break
                            if (!change.pressed) break
                            aim(change.position)
                            change.consume()
                        }
                        aimAt(ARM_REST)
                    }
                }
        ) {
            val s = size.minDimension / 200f
            withTransform({
                translate((size.width - 200f * s) / 2f, (size.height - 200f * s) / 2f)
                scale(s, s, Offset.Zero)
            }) {
                val c = Offset(100f, 100f)
                drawCircle(surface.copy(alpha = 0.55f), 92f, c)
                drawCircle(line, 92f, c, style = Stroke(1.5f))
                drawCircle(line, 62f, c, style = Stroke(1.5f, pathEffect = PathEffect.dashPathEffect(floatArrayOf(2f, 7f))))
                val sweep = arm - ARC_START
                if (abs(sweep) >= 0.5f) {
                    // Compose's angles start at 3 o'clock.
                    drawArc(
                        accent,
                        ARC_START - 90f,
                        sweep,
                        useCenter = false,
                        topLeft = Offset(100f - ARC_RADIUS, 100f - ARC_RADIUS),
                        size = Size(2 * ARC_RADIUS, 2 * ARC_RADIUS),
                        style = Stroke(7f, cap = StrokeCap.Round),
                    )
                }
                rotate(arm, c) {
                    drawLine(muted, Offset(45f, 69f), Offset(91.75f, 95.35f), 6f, StrokeCap.Round)
                    drawLine(muted, Offset(91.75f, 95.35f), Offset(100f, 100f), 1.5f, StrokeCap.Round)
                    drawLine(muted, Offset(45f, 69f), Offset(94.5f, 41.1f), 6f, StrokeCap.Round)
                    val lead =
                        Path().apply {
                            moveTo(95.97f, 43.71f)
                            lineTo(93.03f, 38.49f)
                            lineTo(100f, 38f)
                            close()
                        }
                    drawPath(lead, text)
                    drawLine(muted, Offset(45f, 69f), Offset(31f, 69f), 4f, StrokeCap.Round)
                    drawCircle(surface, 6f, Offset(45f, 69f))
                    drawCircle(muted, 6f, Offset(45f, 69f), style = Stroke(2f))
                }
                drawCircle(muted, 3f, c)
            }
        }
    }
}

// Sidebar card ------------------------------------------------------------------------------------

/**
 * The sidebar's "Compass updated" card, above the bar of spaces, after an update whose notes have
 * a lead: What's New opens the screen, × closes the card; both mark the version seen in every
 * window.
 */
@Composable
fun WhatsNewNotice(lead: String, onOpen: () -> Unit, onDismiss: () -> Unit) {
    val accent = MaterialTheme.colorScheme.primary
    Row(
        Modifier.fillMaxWidth()
            .padding(horizontal = 12.dp, vertical = 6.dp)
            .shadow(10.dp, RoundedCornerShape(14.dp), ambientColor = accent.copy(alpha = 0.25f), spotColor = accent.copy(alpha = 0.25f))
            .clip(RoundedCornerShape(14.dp))
            .background(MaterialTheme.colorScheme.surfaceContainerHigh)
            .border(1.dp, accent.copy(alpha = 0.35f), RoundedCornerShape(14.dp))
            .padding(12.dp),
        horizontalArrangement = Arrangement.spacedBy(10.dp),
    ) {
        val pulse by
            rememberInfiniteTransition(label = "pulse")
                .animateFloat(0.55f, 1f, infiniteRepeatable(tween(900), RepeatMode.Reverse), label = "a")
        Sym(R.drawable.compass_sym_auto_awesome, 17f, accent.copy(alpha = pulse))
        Column(Modifier.weight(1f), verticalArrangement = Arrangement.spacedBy(4.dp)) {
            Text(stringResource(R.string.compass_whats_new_updated), style = MaterialTheme.typography.labelLarge, fontWeight = FontWeight.SemiBold)
            Text(lead, style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.onSurfaceVariant)
            Text(
                stringResource(R.string.compass_whats_new),
                style = MaterialTheme.typography.labelLarge,
                fontWeight = FontWeight.SemiBold,
                color = accent,
                modifier = Modifier.padding(top = 2.dp).clip(RoundedCornerShape(6.dp)).clickable { onOpen() },
            )
        }
        Box(Modifier.size(28.dp).clip(CircleShape).clickable { onDismiss() }, contentAlignment = Alignment.Center) {
            Sym(R.drawable.compass_sym_close, 13f, MaterialTheme.colorScheme.onSurfaceVariant)
        }
    }
}
