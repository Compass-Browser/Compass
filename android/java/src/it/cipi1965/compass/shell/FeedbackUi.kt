// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

package it.cipi1965.compass.shell

import android.content.Context
import android.graphics.Bitmap
import android.view.View
import androidx.activity.OnBackPressedDispatcherOwner
import androidx.activity.setViewTreeOnBackPressedDispatcherOwner
import androidx.compose.foundation.Image
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.horizontalScroll
import androidx.compose.foundation.isSystemInDarkTheme
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.imePadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.text.input.InputTransformation
import androidx.compose.foundation.text.input.TextFieldLineLimits
import androidx.compose.foundation.text.input.TextFieldState
import androidx.compose.foundation.text.input.clearText
import androidx.compose.foundation.text.input.maxLengthTrim
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.Button
import androidx.compose.material3.Checkbox
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.SegmentedButton
import androidx.compose.material3.SegmentedButtonDefaults
import androidx.compose.material3.SingleChoiceSegmentedButtonRow
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.ImageBitmap
import androidx.compose.ui.graphics.asAndroidBitmap
import androidx.compose.ui.graphics.asImageBitmap
import androidx.compose.ui.layout.ContentScale
import androidx.compose.ui.platform.ComposeView
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.heading
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.lifecycle.LifecycleOwner
import androidx.lifecycle.setViewTreeLifecycleOwner
import androidx.savedstate.SavedStateRegistryOwner
import androidx.savedstate.setViewTreeSavedStateRegistryOwner
import it.cipi1965.compass.R

/**
 * The feedback form and the crash prompt (docs/design/analytics.md, "Android"), one sheet: the
 * desktop's compass://compass-feedback in Compose. Nothing is sent until Send; "See what's sent"
 * shows the exact report.
 */
object FeedbackUi {
    /** The form's limits, as the schema's. */
    const val MAX_TEXT = 5000
    const val MAX_CONTACT = 200
    const val MAX_NOTE = 2000

    enum class Mode {
        FEEDBACK,
        CRASHES,
    }

    enum class Phase {
        EDITING,
        SENDING,
        SENT,
        FAILED,
    }

    /** A crash the prompt lists: its id, the process ("Compass", "A page"…) and when. */
    class Crash(@JvmField val id: String, @JvmField val label: String, @JvmField val time: String)

    interface Listener {
        /** The feedback report as it would be sent now, as JSON; empty while it can't be sent. */
        fun previewFeedback(): String

        /** The ticked crashes' reports, as JSON. */
        fun previewCrashes(): String

        fun onSend()

        /** "Add images…": the photo picker, whose images come to State.addImages(). */
        fun onAddImages()

        /** Cancel, Don't send, Close, or the sheet swiped away: nothing more is sent. */
        fun onDismiss()
    }

    class State {
        var open by mutableStateOf(false)
        var mode by mutableStateOf(Mode.FEEDBACK)
        var phase by mutableStateOf(Phase.EDITING)
        /** "bug" or "idea". */
        var kind by mutableStateOf("bug")
        val text = TextFieldState()
        val contact = TextFieldState()
        /** The page's picture, taken as the form opened; null when there's none to offer. */
        var screenshot by mutableStateOf<ImageBitmap?>(null)
        var addScreenshot by mutableStateOf(false)
        /** The user's own images. */
        var images by mutableStateOf<List<ImageBitmap>>(emptyList())
        var readingImages by mutableStateOf(false)
        var imageFailed by mutableStateOf(false)
        /** System info starts ticked; the picture doesn't. */
        var addSystem by mutableStateOf(true)
        var crashes by mutableStateOf<List<Crash>>(emptyList())
        var ticked by mutableStateOf<Set<String>>(emptySet())
        val note = TextFieldState()

        /** The fields' text, for FeedbackSheet. */
        fun textValue(): String = text.text.toString()

        fun contactValue(): String = contact.text.toString()

        fun noteValue(): String = note.text.toString()

        /** The page's picture, from the bitmap the screenshot's JPEG decodes to. */
        fun setScreenshotBitmap(bitmap: Bitmap?) {
            screenshot = bitmap?.asImageBitmap()
        }

        fun screenshotBitmap(): Bitmap? = screenshot?.asAndroidBitmap()

        fun imageBitmaps(): List<Bitmap> = images.map { it.asAndroidBitmap() }

        /** Images just read; |failed| if one couldn't be. */
        fun addImages(added: List<Bitmap>, failed: Boolean) {
            images = (images + added.map { it.asImageBitmap() }).take(FeedbackPictures.MAX_IMAGES)
            imageFailed = failed
            readingImages = false
        }

        fun clearImages() {
            images = emptyList()
            imageFailed = false
            readingImages = false
        }

        /** Send can go: text for feedback, a ticked crash for the prompt. */
        val canSend: Boolean
            get() =
                phase != Phase.SENDING &&
                    if (mode == Mode.FEEDBACK) text.text.isNotBlank() && !readingImages else ticked.isNotEmpty()

        /** A fresh form or prompt. */
        fun reset(mode: Mode) {
            this.mode = mode
            phase = Phase.EDITING
            kind = "bug"
            text.clearText()
            contact.clearText()
            screenshot = null
            addScreenshot = false
            clearImages()
            addSystem = true
            crashes = emptyList()
            ticked = emptySet()
            note.clearText()
        }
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
            CompassTheme(dark = isSystemInDarkTheme()) {
                CompassSheet(state.open, onDismiss = { listener.onDismiss() }) { FeedbackSheet(state, listener) }
            }
        }
        return view
    }
}

/** A report's JSON, as it would be sent: monospace, scrolling sideways. */
@Composable
internal fun ReportJson(json: String) {
    Text(
        json,
        Modifier.fillMaxWidth()
            .clip(RoundedCornerShape(12.dp))
            .background(MaterialTheme.colorScheme.onSurface.copy(alpha = 0.06f))
            .horizontalScroll(rememberScrollState())
            .padding(12.dp),
        fontFamily = FontFamily.Monospace,
        fontSize = 12.sp,
        lineHeight = 16.sp,
        softWrap = false,
    )
}

@Composable
private fun FeedbackSheet(state: FeedbackUi.State, listener: FeedbackUi.Listener) {
    Column(
        Modifier.fillMaxWidth()
            .verticalScroll(rememberScrollState())
            .imePadding()
            .padding(start = 20.dp, end = 20.dp, bottom = 20.dp),
        verticalArrangement = Arrangement.spacedBy(14.dp),
    ) {
        val crashes = state.mode == FeedbackUi.Mode.CRASHES
        if (state.phase == FeedbackUi.Phase.SENT) {
            Heading(stringResource(R.string.compass_feedback_sent_title))
            Text(stringResource(R.string.compass_feedback_sent_text), color = MaterialTheme.colorScheme.onSurfaceVariant)
            Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.End) {
                Button(onClick = listener::onDismiss) { Text(stringResource(R.string.compass_feedback_close)) }
            }
            return@Column
        }
        Heading(
            stringResource(if (crashes) R.string.compass_feedback_crash_title else R.string.compass_feedback_title)
        )
        val editing = state.phase != FeedbackUi.Phase.SENDING
        if (crashes) CrashForm(state, editing) else FeedbackForm(state, editing, listener)
        WhatsSent(state, listener)
        if (state.phase == FeedbackUi.Phase.FAILED) {
            Column(verticalArrangement = Arrangement.spacedBy(2.dp)) {
                Text(
                    stringResource(R.string.compass_feedback_failed_title),
                    fontWeight = FontWeight.Medium,
                    color = MaterialTheme.colorScheme.error,
                )
                Text(stringResource(R.string.compass_feedback_failed_text), color = MaterialTheme.colorScheme.error, fontSize = 14.sp)
            }
        }
        Row(
            Modifier.fillMaxWidth(),
            horizontalArrangement = Arrangement.spacedBy(8.dp, Alignment.End),
            verticalAlignment = Alignment.CenterVertically,
        ) {
            TextButton(onClick = listener::onDismiss) {
                Text(stringResource(if (crashes) R.string.compass_feedback_dont_send else R.string.compass_cancel))
            }
            Button(onClick = listener::onSend, enabled = state.canSend) {
                if (state.phase == FeedbackUi.Phase.SENDING) {
                    CircularProgressIndicator(Modifier.size(16.dp), strokeWidth = 2.dp)
                    Spacer(Modifier.size(8.dp))
                    Text(stringResource(R.string.compass_feedback_sending))
                } else {
                    Text(stringResource(R.string.compass_feedback_send))
                }
            }
        }
    }
}

@Composable
private fun Heading(text: String) {
    Text(text, Modifier.semantics { heading() }, fontSize = 22.sp, fontWeight = FontWeight.Bold, lineHeight = 28.sp)
}

/** Bug or idea, the text, an optional email, then the picture (unticked) and system info (ticked). */
@Composable
private fun FeedbackForm(state: FeedbackUi.State, editing: Boolean, listener: FeedbackUi.Listener) {
    val kindLabel = stringResource(R.string.compass_feedback_kind)
    SingleChoiceSegmentedButtonRow(Modifier.fillMaxWidth().semantics { contentDescription = kindLabel }) {
        val kinds = listOf("bug" to R.string.compass_feedback_bug, "idea" to R.string.compass_feedback_idea)
        kinds.forEachIndexed { i, (kind, label) ->
            SegmentedButton(
                selected = state.kind == kind,
                onClick = { state.kind = kind },
                enabled = editing,
                shape = SegmentedButtonDefaults.itemShape(i, kinds.size),
            ) { Text(stringResource(label)) }
        }
    }
    OutlinedTextField(
        state = state.text,
        inputTransformation = InputTransformation.maxLengthTrim(FeedbackUi.MAX_TEXT),
        enabled = editing,
        modifier = Modifier.fillMaxWidth().heightIn(min = 140.dp),
        placeholder = {
            Text(
                stringResource(
                    if (state.kind == "idea") R.string.compass_feedback_idea_placeholder
                    else R.string.compass_feedback_bug_placeholder
                )
            )
        },
    )
    OutlinedTextField(
        state = state.contact,
        inputTransformation = InputTransformation.maxLengthTrim(FeedbackUi.MAX_CONTACT),
        enabled = editing,
        lineLimits = TextFieldLineLimits.SingleLine,
        modifier = Modifier.fillMaxWidth(),
        placeholder = { Text(stringResource(R.string.compass_feedback_contact)) },
    )
    val screenshot = state.screenshot
    if (screenshot != null) {
        CheckRow(stringResource(R.string.compass_feedback_screenshot), state.addScreenshot, editing) {
            state.addScreenshot = it
        }
        if (state.addScreenshot) {
            Image(
                screenshot,
                contentDescription = stringResource(R.string.compass_feedback_screenshot),
                contentScale = ContentScale.Fit,
                modifier = Modifier.fillMaxWidth().heightIn(max = 220.dp).clip(RoundedCornerShape(12.dp)),
            )
        }
    }
    OwnImages(state, editing, listener)
    CheckRow(stringResource(R.string.compass_feedback_system), state.addSystem, editing) { state.addSystem = it }
    Text(
        stringResource(R.string.compass_feedback_privacy_note),
        fontSize = 13.sp,
        lineHeight = 18.sp,
        color = MaterialTheme.colorScheme.onSurfaceVariant,
    )
}

/** "Add images…", and the ones added, each with its button to take it out. */
@Composable
private fun OwnImages(state: FeedbackUi.State, editing: Boolean, listener: FeedbackUi.Listener) {
    val remove = stringResource(R.string.compass_feedback_remove_image)
    if (state.images.isNotEmpty()) {
        Row(
            Modifier.fillMaxWidth().horizontalScroll(rememberScrollState()),
            horizontalArrangement = Arrangement.spacedBy(10.dp),
        ) {
            for (image in state.images) {
                Box {
                    Image(
                        image,
                        contentDescription = null,
                        contentScale = ContentScale.Crop,
                        modifier = Modifier.size(88.dp).clip(RoundedCornerShape(12.dp)),
                    )
                    // 40 dp to touch, a smaller circle to see.
                    Box(
                        Modifier.align(Alignment.TopEnd)
                            .size(40.dp)
                            .clickable(enabled = editing, role = Role.Button, onClickLabel = remove) {
                                state.images = state.images.filter { it !== image }
                            }
                            .semantics { contentDescription = remove },
                        contentAlignment = Alignment.Center,
                    ) {
                        Text(
                            "\u00D7",
                            Modifier.size(24.dp)
                                .clip(RoundedCornerShape(12.dp))
                                .background(Color.Black.copy(alpha = 0.6f)),
                            color = Color.White,
                            fontSize = 17.sp,
                            lineHeight = 24.sp,
                            textAlign = TextAlign.Center,
                        )
                    }
                }
            }
        }
    }
    if (state.images.size < FeedbackPictures.MAX_IMAGES) {
        TextButton(onClick = listener::onAddImages, enabled = editing && !state.readingImages) {
            if (state.readingImages) {
                CircularProgressIndicator(Modifier.size(16.dp), strokeWidth = 2.dp)
                Spacer(Modifier.size(8.dp))
            }
            Text(stringResource(R.string.compass_feedback_add_images))
        }
    }
    if (state.imageFailed) {
        Text(
            stringResource(R.string.compass_feedback_image_failed),
            color = MaterialTheme.colorScheme.error,
            fontSize = 14.sp,
        )
    }
}

/** The crashes, each unticked, an optional note, and what a dump can hold. */
@Composable
private fun CrashForm(state: FeedbackUi.State, editing: Boolean) {
    Text(stringResource(R.string.compass_feedback_crash_text), color = MaterialTheme.colorScheme.onSurfaceVariant)
    Column {
        for (crash in state.crashes) {
            CheckRow(crash.label, crash.id in state.ticked, editing, subtitle = crash.time) {
                state.ticked = if (it) state.ticked + crash.id else state.ticked - crash.id
            }
        }
    }
    OutlinedTextField(
        state = state.note,
        inputTransformation = InputTransformation.maxLengthTrim(FeedbackUi.MAX_NOTE),
        enabled = editing,
        modifier = Modifier.fillMaxWidth().heightIn(min = 90.dp),
        placeholder = { Text(stringResource(R.string.compass_feedback_crash_note)) },
    )
    Text(
        stringResource(R.string.compass_feedback_crash_memory_note),
        fontSize = 13.sp,
        lineHeight = 18.sp,
        color = MaterialTheme.colorScheme.onSurfaceVariant,
    )
}

/** "See what's sent": the exact report, which follows the form as it changes. */
@Composable
private fun WhatsSent(state: FeedbackUi.State, listener: FeedbackUi.Listener) {
    var shown by remember { mutableStateOf(false) }
    TextButton(onClick = { shown = !shown }) { Text(stringResource(R.string.compass_analytics_whats_sent)) }
    if (!shown) return
    val json =
        if (state.mode == FeedbackUi.Mode.CRASHES) listener.previewCrashes() else listener.previewFeedback()
    if (json.isNotEmpty()) ReportJson(json)
    if (state.mode == FeedbackUi.Mode.FEEDBACK && state.addScreenshot && state.screenshot != null) {
        Text(
            stringResource(R.string.compass_feedback_whats_sent_picture),
            fontSize = 13.sp,
            color = MaterialTheme.colorScheme.onSurfaceVariant,
        )
    }
    if (state.mode == FeedbackUi.Mode.FEEDBACK && state.images.isNotEmpty()) {
        Text(
            stringResource(R.string.compass_feedback_whats_sent_images),
            fontSize = 13.sp,
            color = MaterialTheme.colorScheme.onSurfaceVariant,
        )
    }
}

@Composable
private fun CheckRow(
    title: String,
    checked: Boolean,
    enabled: Boolean,
    subtitle: String? = null,
    onChange: (Boolean) -> Unit,
) {
    Row(
        Modifier.fillMaxWidth()
            .clip(RoundedCornerShape(12.dp))
            .clickable(enabled = enabled, role = Role.Checkbox) { onChange(!checked) }
            .padding(vertical = 4.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        Checkbox(checked = checked, onCheckedChange = null, enabled = enabled, modifier = Modifier.padding(end = 12.dp))
        Column(Modifier.weight(1f)) {
            Text(title)
            if (subtitle != null) {
                Text(subtitle, fontSize = 13.sp, color = MaterialTheme.colorScheme.onSurfaceVariant)
            }
        }
    }
}
