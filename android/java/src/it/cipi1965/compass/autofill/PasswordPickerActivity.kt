// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

package it.cipi1965.compass.autofill

import android.app.KeyguardManager
import android.content.Intent
import android.hardware.biometrics.BiometricManager
import android.hardware.biometrics.BiometricPrompt
import android.os.Build
import android.os.Bundle
import android.os.CancellationSignal
import android.service.autofill.Dataset
import android.service.autofill.Field
import android.service.autofill.Presentations
import android.view.autofill.AutofillId
import android.view.autofill.AutofillManager
import android.view.autofill.AutofillValue
import android.widget.RemoteViews
import androidx.activity.ComponentActivity
import androidx.activity.compose.setContent
import androidx.core.content.IntentCompat
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.isSystemInDarkTheme
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.WindowInsets
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.navigationBars
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.windowInsetsPadding
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.itemsIndexed
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.foundation.text.input.TextFieldLineLimits
import androidx.compose.foundation.text.input.rememberTextFieldState
import it.cipi1965.compass.R
import it.cipi1965.compass.shell.CompassTheme
import org.chromium.chrome.browser.init.ChromeBrowserInitializer
import it.cipi1965.compass.profiles.ProfilesBridge
import org.json.JSONArray

/**
 * The autofill picker (CompassAutofillService): unlocks with the screen lock, lists the saved
 * passwords of every profile (the app's or site's first; under a header per profile when there's
 * more than one, as iOS's AutoFill extension) and fills the one picked.
 */
class PasswordPickerActivity : ComponentActivity() {
    companion object {
        const val EXTRA_USERNAME_ID = CompassAutofillService.EXTRA_USERNAME_ID
        const val EXTRA_PASSWORD_ID = CompassAutofillService.EXTRA_PASSWORD_ID
        const val EXTRA_WEB_DOMAIN = CompassAutofillService.EXTRA_WEB_DOMAIN
        const val EXTRA_PACKAGE = CompassAutofillService.EXTRA_PACKAGE

        /** Words of a package name that say nothing of its site. */
        private val PACKAGE_NOISE =
            setOf("com", "org", "net", "io", "app", "apps", "android", "mobile", "client", "www")

        /**
         * The picker's order: each profile's passwords together, the profile with the best fit
         * first (else in the profiles' order), and within one the best fits first, then by site.
         */
        fun arrange(byProfile: List<List<Entry>>): List<Entry> {
            val inProfile = compareByDescending<Entry> { it.relevance }.thenBy { it.site }
            return byProfile
                .withIndex()
                .sortedWith(
                    compareByDescending<IndexedValue<List<Entry>>> { group -> group.value.maxOfOrNull { it.relevance } ?: 0 }
                        .thenBy { it.index }
                )
                .flatMap { it.value.sortedWith(inProfile) }
        }

        /** How well a saved password's site fits the form: higher first, 0 not at all. */
        fun relevance(site: String, webDomain: String?, packageName: String): Int {
            // An app's own login (saved from it: android://<hash>@<package>/).
            if (site.startsWith("android://")) {
                val app = site.substringAfter('@').substringBefore('/')
                return if (app.isNotEmpty() && app == packageName) 3 else 0
            }
            val host = site.substringAfter("://").substringBefore('/').removePrefix("www.").lowercase()
            if (host.isEmpty()) return 0
            if (!webDomain.isNullOrEmpty()) {
                val domain = webDomain.removePrefix("www.").lowercase()
                if (host == domain) return 3
                if (host.endsWith(".$domain") || domain.endsWith(".$host")) return 2
            }
            // An app: its package's distinctive words in the site's name (com.example.app ->
            // example).
            val words = packageName.lowercase().split('.').filter { it.length > 2 && it !in PACKAGE_NOISE }
            return if (words.any { host.split('.').contains(it) }) 1 else 0
        }
    }

    /**
     * A saved password: |profile| is its profile's place in the list (and its bridge's), |index|
     * its place in that bridge's list.
     */
    class Entry(val profile: Int, val index: Int, val site: String, val username: String, val relevance: Int)

    private val bridges = mutableListOf<PasswordsBridge>()
    private var profileNames = listOf<String>()
    private var entries by mutableStateOf<List<Entry>?>(null)
    private var error by mutableStateOf("")

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        setContent { CompassTheme(dark = isSystemInDarkTheme()) { Picker() } }
        unlock()
    }

    override fun onDestroy() {
        bridges.forEach { it.destroy() }
        bridges.clear()
        super.onDestroy()
    }

    /** The screen lock first, as Chrome asks for it before showing passwords. */
    private fun unlock() {
        val keyguard = getSystemService(KeyguardManager::class.java)
        if (keyguard == null || !keyguard.isDeviceSecure) {
            load()
            return
        }
        val builder = BiometricPrompt.Builder(this).setTitle(getString(R.string.compass_passwords_unlock_title))
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
            builder.setAllowedAuthenticators(
                BiometricManager.Authenticators.BIOMETRIC_WEAK or
                    BiometricManager.Authenticators.DEVICE_CREDENTIAL
            )
        } else {
            // Android 10 only (minSdk 29): setAllowedAuthenticators() comes in 11.
            @Suppress("DEPRECATION") builder.setDeviceCredentialAllowed(true)
        }
        builder
            .build()
            .authenticate(
                CancellationSignal(),
                mainExecutor,
                object : BiometricPrompt.AuthenticationCallback() {
                    override fun onAuthenticationSucceeded(result: BiometricPrompt.AuthenticationResult) {
                        load()
                    }

                    override fun onAuthenticationError(code: Int, message: CharSequence) {
                        cancel()
                    }
                },
            )
    }

    private fun load() {
        try {
            // Compass's browser process, if this is all that runs of it.
            ChromeBrowserInitializer.getInstance().handleSynchronousStartup()
        } catch (e: RuntimeException) {
            error = getString(R.string.compass_passwords_start_failed)
            return
        }
        val webDomain = intent.getStringExtra(EXTRA_WEB_DOMAIN)
        val packageName = intent.getStringExtra(EXTRA_PACKAGE) ?: ""
        // Every profile's: the form isn't any window's.
        val profiles =
            ProfilesBridge.listProfiles().mapNotNull { entry ->
                ProfilesBridge.loadProfileSync(entry.dir)?.let { entry.name to it }
            }
        profileNames = profiles.map { it.first }
        val loaded = arrayOfNulls<List<Entry>>(profiles.size)
        profiles.forEachIndexed { profile, (_, chromeProfile) ->
            val passwords =
                PasswordsBridge(chromeProfile) { json ->
                    val array = JSONArray(json)
                    loaded[profile] =
                        (0 until array.length()).map { i ->
                            val item = array.getJSONObject(i)
                            val site = item.optString("site")
                            Entry(profile, i, site, item.optString("username"), relevance(site, webDomain, packageName))
                        }
                    if (loaded.all { it != null }) entries = arrange(loaded.map { it!! })
                }
            bridges.add(passwords)
        }
        if (bridges.isEmpty()) entries = emptyList()
        bridges.forEach { it.load() }
    }

    private fun fill(entry: Entry) {
        val password = bridges.getOrNull(entry.profile)?.passwordAt(entry.index) ?: return
        val usernameId = IntentCompat.getParcelableExtra(intent, EXTRA_USERNAME_ID, AutofillId::class.java)
        val passwordId =
            IntentCompat.getParcelableExtra(intent, EXTRA_PASSWORD_ID, AutofillId::class.java) ?: return cancel()
        val presentation = RemoteViews(packageName, android.R.layout.simple_list_item_1)
        presentation.setTextViewText(android.R.id.text1, entry.username.ifEmpty { entry.site })
        val dataset =
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) {
                val builder = Dataset.Builder(Presentations.Builder().setMenuPresentation(presentation).build())
                if (usernameId != null) {
                    builder.setField(usernameId, Field.Builder().setValue(AutofillValue.forText(entry.username)).build())
                }
                builder.setField(passwordId, Field.Builder().setValue(AutofillValue.forText(password)).build())
                builder.build()
            } else {
                legacyDataset(presentation, usernameId, entry.username, passwordId, password)
            }
        setResult(RESULT_OK, Intent().putExtra(AutofillManager.EXTRA_AUTHENTICATION_RESULT, dataset))
        finish()
    }

    /** Android 10 to 12, which have only Dataset's older builder (deprecated in 13). */
    @Suppress("DEPRECATION")
    private fun legacyDataset(
        presentation: RemoteViews,
        usernameId: AutofillId?,
        username: String,
        passwordId: AutofillId,
        password: String,
    ): Dataset {
        val builder = Dataset.Builder(presentation)
        if (usernameId != null) builder.setValue(usernameId, AutofillValue.forText(username))
        builder.setValue(passwordId, AutofillValue.forText(password))
        return builder.build()
    }

    private fun cancel() {
        setResult(RESULT_CANCELED)
        finish()
    }

    @androidx.compose.runtime.Composable
    private fun Picker() {
        val queryField = rememberTextFieldState()
        val query = queryField.text.toString()
        Box(
            Modifier.fillMaxSize().background(Color.Black.copy(alpha = 0.32f)).clickable { cancel() }
        ) {
            Surface(
                color = MaterialTheme.colorScheme.surfaceContainerLow,
                shape = RoundedCornerShape(topStart = 28.dp, topEnd = 28.dp),
                modifier =
                    Modifier.align(Alignment.BottomCenter)
                        .fillMaxWidth()
                        .fillMaxHeight(0.7f)
                        // Taps on the sheet don't reach the scrim.
                        .clickable(interactionSource = remember { MutableInteractionSource() }, indication = null) {},
            ) {
                Column(
                    Modifier.fillMaxSize().windowInsetsPadding(WindowInsets.navigationBars).padding(16.dp),
                    verticalArrangement = Arrangement.spacedBy(12.dp),
                ) {
                    Text(stringResource(R.string.compass_passwords_title), style = MaterialTheme.typography.titleLarge)
                    val list = entries
                    when {
                        error.isNotEmpty() -> Text(error, color = MaterialTheme.colorScheme.error)
                        list == null -> Text(stringResource(R.string.compass_passwords_unlocking), color = MaterialTheme.colorScheme.onSurfaceVariant)
                        list.isEmpty() ->
                            Text(
                                stringResource(R.string.compass_passwords_empty),
                                color = MaterialTheme.colorScheme.onSurfaceVariant,
                            )
                        else -> {
                            OutlinedTextField(
                                state = queryField,
                                placeholder = { Text(stringResource(R.string.compass_search)) },
                                lineLimits = TextFieldLineLimits.SingleLine,
                                modifier = Modifier.fillMaxWidth(),
                            )
                            val shown =
                                list.filter {
                                    query.isBlank() ||
                                        it.site.contains(query, ignoreCase = true) ||
                                        it.username.contains(query, ignoreCase = true)
                                }
                            LazyColumn(Modifier.weight(1f)) {
                                itemsIndexed(shown) { i, entry ->
                                    val noUsername = stringResource(R.string.compass_passwords_no_username)
                                    // A header per profile when there's more than one; with one, the
                                    // passwords that don't fit the form under "Other passwords".
                                    if (profileNames.size > 1) {
                                        if (i == 0 || shown[i - 1].profile != entry.profile) {
                                            Text(
                                                profileNames[entry.profile],
                                                style = MaterialTheme.typography.labelLarge,
                                                color = MaterialTheme.colorScheme.onSurfaceVariant,
                                                modifier = Modifier.padding(top = if (i > 0) 12.dp else 0.dp, bottom = 4.dp),
                                            )
                                        }
                                    } else if (i > 0 && entry.relevance == 0 && shown[i - 1].relevance > 0) {
                                        Text(
                                            stringResource(R.string.compass_passwords_other),
                                            style = MaterialTheme.typography.labelLarge,
                                            color = MaterialTheme.colorScheme.onSurfaceVariant,
                                            modifier = Modifier.padding(top = 12.dp, bottom = 4.dp),
                                        )
                                    }
                                    Column(
                                        Modifier.fillMaxWidth()
                                            .clip(RoundedCornerShape(12.dp))
                                            .clickable { fill(entry) }
                                            .padding(horizontal = 8.dp, vertical = 10.dp)
                                    ) {
                                        Text(
                                            entry.site.substringAfter("://").substringBefore('/'),
                                            style = MaterialTheme.typography.bodyLarge,
                                            maxLines = 1,
                                            overflow = TextOverflow.Ellipsis,
                                        )
                                        Text(
                                            entry.username.ifEmpty { noUsername },
                                            style = MaterialTheme.typography.bodySmall,
                                            color = MaterialTheme.colorScheme.onSurfaceVariant,
                                            maxLines = 1,
                                            overflow = TextOverflow.Ellipsis,
                                        )
                                    }
                                }
                            }
                        }
                    }
                    TextButton(onClick = { cancel() }, modifier = Modifier.align(Alignment.End)) { Text(stringResource(R.string.compass_cancel)) }
                }
            }
        }
    }
}
