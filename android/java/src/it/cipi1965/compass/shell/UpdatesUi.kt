// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

package it.cipi1965.compass.shell

import android.text.format.Formatter
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.draw.shadow
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import it.cipi1965.compass.R
import it.cipi1965.compass.ui.CardRow
import it.cipi1965.compass.ui.CardSection
import it.cipi1965.compass.ui.SwitchRow
import it.cipi1965.compass.updates.AppUpdates
import it.cipi1965.compass.updates.AppUpdates.Phase

/** What the update is: ready to install, or there to download. */
@Composable
private fun updateTitle(status: AppUpdates.Status): String =
    stringResource(if (status.downloaded) R.string.compass_update_ready else R.string.compass_update_available)

/** What Compass is doing with it, or what went wrong; null: neither. */
@Composable
private fun updateProgress(status: AppUpdates.Status): String? =
    when (status.phase) {
        Phase.CHECKING -> stringResource(R.string.compass_update_checking)
        Phase.UP_TO_DATE -> stringResource(R.string.compass_update_up_to_date)
        Phase.CHECK_FAILED -> stringResource(R.string.compass_update_check_failed)
        Phase.DOWNLOADING -> stringResource(R.string.compass_update_downloading, status.percent)
        Phase.INSTALLING -> stringResource(R.string.compass_update_installing)
        Phase.DOWNLOAD_FAILED -> stringResource(R.string.compass_update_download_failed)
        Phase.INSTALL_FAILED -> stringResource(R.string.compass_update_install_failed)
        Phase.NO_SPACE ->
            stringResource(R.string.compass_update_no_space, Formatter.formatShortFileSize(LocalContext.current, status.bytes))
        Phase.IDLE, Phase.AVAILABLE, Phase.READY -> null
    }

@Composable
private fun updateVersion(status: AppUpdates.Status): String =
    if (status.downloaded) stringResource(R.string.compass_update_version, status.version)
    else
        stringResource(
            R.string.compass_update_version_size,
            status.version,
            Formatter.formatShortFileSize(LocalContext.current, status.bytes),
        )

/** The button's label; null while Compass is busy with it. */
@Composable
private fun updateButton(status: AppUpdates.Status): String? =
    when (status.phase) {
        Phase.AVAILABLE, Phase.READY, Phase.DOWNLOAD_FAILED, Phase.INSTALL_FAILED, Phase.NO_SPACE ->
            stringResource(if (status.downloaded) R.string.compass_update_install else R.string.compass_update_download)
        else -> null
    }

/**
 * The sidebar's card about an update of the GitHub APK (AppUpdates), like the desktop's "Update
 * ready": what's in it, and Install, or Download when Compass doesn't by itself. × puts it away
 * until the next version.
 */
@Composable
fun UpdateNotice(onAct: () -> Unit, onDismiss: () -> Unit) {
    val status = AppUpdates.status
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
        Sym(R.drawable.compass_sym_download, 17f, accent)
        Column(Modifier.weight(1f), verticalArrangement = Arrangement.spacedBy(4.dp)) {
            Text(updateTitle(status), style = MaterialTheme.typography.labelLarge, fontWeight = FontWeight.SemiBold)
            Text(
                updateProgress(status) ?: AppUpdates.lead.ifEmpty { updateVersion(status) },
                style = MaterialTheme.typography.bodySmall,
                color = MaterialTheme.colorScheme.onSurfaceVariant,
            )
            updateButton(status)?.let { label ->
                Text(
                    label,
                    style = MaterialTheme.typography.labelLarge,
                    fontWeight = FontWeight.SemiBold,
                    color = accent,
                    modifier = Modifier.padding(top = 2.dp).clip(RoundedCornerShape(6.dp)).clickable(role = Role.Button) { onAct() },
                )
            }
        }
        val close = stringResource(R.string.compass_close)
        Box(
            Modifier.size(28.dp)
                .clip(CircleShape)
                .clickable(role = Role.Button) { onDismiss() }
                .semantics { contentDescription = close },
            contentAlignment = Alignment.Center,
        ) {
            Sym(R.drawable.compass_sym_close, 13f, MaterialTheme.colorScheme.onSurfaceVariant)
        }
    }
}

/** Settings' Updates, in a copy that updates itself. */
@Composable
fun UpdatesSection(onCheck: () -> Unit, onAct: () -> Unit, onSetAutomatic: (Boolean) -> Unit) {
    if (!AppUpdates.available) return
    val status = AppUpdates.status
    val found = status.version.isNotEmpty()
    CardSection(stringResource(R.string.compass_update_section)) {
        CardRow(
            if (found) updateTitle(status) else stringResource(R.string.compass_update_check),
            subtitle = updateProgress(status) ?: if (found) updateVersion(status) else "",
            trailing = { updateButton(status)?.let { label -> TextButton(onClick = onAct) { Text(label) } } },
            onClick = { if (!found) onCheck() else if (status.phase != Phase.DOWNLOADING && status.phase != Phase.INSTALLING) onAct() },
        ) {
            MenuIcon(if (found) R.drawable.compass_sym_download else R.drawable.compass_sym_refresh)
        }
        SwitchRow(
            title = stringResource(R.string.compass_update_auto),
            subtitle = stringResource(R.string.compass_update_auto_summary),
            checked = AppUpdates.automatic,
            enabled = true,
            onCheckedChange = onSetAutomatic,
        )
    }
}
