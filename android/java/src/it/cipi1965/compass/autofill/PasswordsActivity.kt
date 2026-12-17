// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

package it.cipi1965.compass.autofill

import android.app.Activity
import android.content.ClipData
import android.content.ClipDescription
import android.content.ClipboardManager
import android.content.Context
import android.content.Intent
import android.os.Build
import android.os.Bundle
import android.os.PersistableBundle
import android.widget.Toast
import androidx.activity.ComponentActivity
import androidx.activity.compose.BackHandler
import androidx.activity.compose.setContent
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.isSystemInDarkTheme
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.WindowInsets
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.navigationBars
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.safeDrawing
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.windowInsetsPadding
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.text.input.TextFieldLineLimits
import androidx.compose.foundation.text.input.TextFieldState
import androidx.compose.foundation.text.input.rememberTextFieldState
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.Switch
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
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.core.view.WindowCompat
import it.cipi1965.compass.CompassShellHook
import it.cipi1965.compass.R
import it.cipi1965.compass.profiles.ProfilesBridge
import it.cipi1965.compass.shell.Card
import it.cipi1965.compass.shell.CardSection
import it.cipi1965.compass.shell.CompassSheet
import it.cipi1965.compass.shell.CompassTheme
import it.cipi1965.compass.shell.SiteIcon
import it.cipi1965.compass.shell.Sym
import org.chromium.chrome.browser.init.ChromeBrowserInitializer
import org.chromium.chrome.browser.profiles.Profile
import org.chromium.chrome.browser.profiles.ProfileManager
import org.chromium.chrome.browser.settings.SettingsNavigationFactory
import org.chromium.components.browser_ui.settings.SettingsNavigation.SettingsFragment
import org.json.JSONArray

/**
 * Settings → Passwords (docs/design/android.md, "Passwords"): a profile's saved passwords, in the
 * login database Compass keeps on Android, and the switches for saving them. Chrome's code opens
 * it wherever it would open Google Password Manager (CompassShellHook.showPasswords()). The list
 * shows sites and usernames; a password shows, copies or changes only after the screen lock, as
 * in Chrome.
 */
class PasswordsActivity : ComponentActivity() {
    companion object {
        /** Opens it for |profile| (its window's). */
        @JvmStatic
        fun start(context: Context, profile: Profile) {
            val intent =
                Intent(context, PasswordsActivity::class.java)
                    .putExtra(CompassShellHook.EXTRA_PROFILE_DIR, ProfilesBridge.profileDir(profile))
            if (context !is Activity) intent.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)
            context.startActivity(intent)
        }

        /** A login's site as the list shows it: the host, or an app's package. */
        fun siteLabel(site: String): String {
            if (site.startsWith("android://")) return site.substringAfter('@').substringBefore('/')
            return site.substringAfter("://").substringBefore('/').removePrefix("www.")
        }

        /** The list's order: by site, then username; |query| keeps those whose either has it. */
        fun arrange(logins: List<Login>, query: String): List<Login> =
            logins
                .filter {
                    query.isBlank() ||
                        siteLabel(it.site).contains(query.trim(), ignoreCase = true) ||
                        it.username.contains(query.trim(), ignoreCase = true)
                }
                .sortedWith(compareBy({ siteLabel(it.site).lowercase() }, { it.username.lowercase() }))
    }

    /** A saved password: |index| is its place in the bridge's list (passwordAt()'s). */
    class Login(val index: Int, val site: String, val url: String, val username: String)

    private var bridge: PasswordsBridge? = null
    private var logins by mutableStateOf<List<Login>?>(null)
    private var offerToSave by mutableStateOf(true)
    private var autoSignIn by mutableStateOf(true)
    private var error by mutableStateOf("")
    // The screen lock passed, for as long as the screen is open.
    private var unlocked = false
    private var selected by mutableStateOf<Login?>(null)
    // The selected login's password, once it's been asked for.
    private var password by mutableStateOf<String?>(null)
    private var revealed by mutableStateOf(false)
    private var editing by mutableStateOf(false)
    private var deleting by mutableStateOf(false)

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        WindowCompat.enableEdgeToEdge(window)
        setContent { CompassTheme(dark = isSystemInDarkTheme()) { Screen() } }
        val profile =
            try {
                ChromeBrowserInitializer.getInstance().handleSynchronousStartup()
                intent.getStringExtra(CompassShellHook.EXTRA_PROFILE_DIR)?.let { ProfilesBridge.loadProfileSync(it) }
                    ?: ProfileManager.getLastUsedRegularProfile()
            } catch (e: RuntimeException) {
                null
            }
        if (profile == null) {
            error = getString(R.string.compass_passwords_start_failed)
            return
        }
        val passwords =
            PasswordsBridge(profile) { json ->
                val array = JSONArray(json)
                logins =
                    (0 until array.length()).map { i ->
                        val item = array.getJSONObject(i)
                        Login(i, item.optString("site"), item.optString("url"), item.optString("username"))
                    }
            }
        bridge = passwords
        offerToSave = passwords.offerToSave()
        autoSignIn = passwords.autoSignIn()
        passwords.load()
    }

    override fun onDestroy() {
        bridge?.destroy()
        bridge = null
        super.onDestroy()
    }

    /** |action| once the screen lock has passed: at once if it already has on this screen. */
    private fun whenUnlocked(action: () -> Unit) {
        if (unlocked) {
            action()
            return
        }
        ScreenLock.unlock(
            this,
            getString(R.string.compass_pwm_unlock_title),
            onUnlocked = {
                unlocked = true
                action()
            },
            onCancelled = {},
        )
    }

    /** The selected login's password, read once the screen lock has passed. */
    private fun withPassword(action: (String) -> Unit) {
        val login = selected ?: return
        whenUnlocked {
            val value = password ?: bridge?.passwordAt(login.index) ?: return@whenUnlocked
            password = value
            action(value)
        }
    }

    private fun select(login: Login?) {
        selected = login
        password = null
        revealed = false
        editing = false
        deleting = false
    }

    private fun copy(text: String, sensitive: Boolean) {
        val clipboard = getSystemService(ClipboardManager::class.java) ?: return
        val clip = ClipData.newPlainText("", text)
        if (sensitive && Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) {
            // Android 13+ shows it masked in its clipboard preview.
            clip.description.extras = PersistableBundle().apply { putBoolean(ClipDescription.EXTRA_IS_SENSITIVE, true) }
        }
        clipboard.setPrimaryClip(clip)
        // Android 13+ confirms copies itself.
        if (Build.VERSION.SDK_INT < Build.VERSION_CODES.TIRAMISU) {
            Toast.makeText(this, R.string.compass_pwm_copied, Toast.LENGTH_SHORT).show()
        }
    }

    private fun openPaymentsAndAddresses() {
        SettingsNavigationFactory.createSettingsNavigation().startSettings(this, SettingsFragment.AUTOFILL_AND_PASSWORDS)
    }

    @Composable
    private fun Screen() {
        val query = rememberTextFieldState()
        BackHandler { finish() }
        Box(
            Modifier.fillMaxSize().background(MaterialTheme.colorScheme.surface).windowInsetsPadding(WindowInsets.safeDrawing)
        ) {
            Column(Modifier.fillMaxSize()) {
                Row(
                    Modifier.fillMaxWidth().height(64.dp).padding(horizontal = 4.dp),
                    verticalAlignment = Alignment.CenterVertically,
                ) {
                    Box(
                        Modifier.size(48.dp).clip(CircleShape).clickable { finish() },
                        contentAlignment = Alignment.Center,
                    ) {
                        Sym(R.drawable.compass_sym_arrow_back, 20f)
                    }
                    Text(
                        stringResource(R.string.compass_settings_passwords),
                        style = MaterialTheme.typography.titleLarge,
                        modifier = Modifier.padding(start = 4.dp),
                    )
                }
                if (error.isNotEmpty()) {
                    Text(error, color = MaterialTheme.colorScheme.error, modifier = Modifier.padding(16.dp))
                } else {
                    PasswordList(query)
                }
            }
        }
        Details()
    }

    @Composable
    private fun PasswordList(query: TextFieldState) {
        val all = logins
        LazyColumn(Modifier.fillMaxSize().padding(horizontal = 16.dp)) {
            item {
                Card {
                    SwitchRow(
                        stringResource(R.string.compass_pwm_offer_to_save),
                        stringResource(R.string.compass_pwm_offer_to_save_summary),
                        offerToSave,
                    ) {
                        offerToSave = it
                        bridge?.setOfferToSave(it)
                    }
                    SwitchRow(
                        stringResource(R.string.compass_pwm_auto_sign_in),
                        stringResource(R.string.compass_pwm_auto_sign_in_summary),
                        autoSignIn,
                    ) {
                        autoSignIn = it
                        bridge?.setAutoSignIn(it)
                    }
                }
            }
            if (all != null && all.isNotEmpty()) {
                item {
                    OutlinedTextField(
                        state = query,
                        placeholder = { Text(stringResource(R.string.compass_search)) },
                        lineLimits = TextFieldLineLimits.SingleLine,
                        modifier = Modifier.fillMaxWidth().padding(top = 16.dp),
                    )
                }
            }
            item {
                CardSection(stringResource(R.string.compass_pwm_saved)) {
                    val shown = all?.let { arrange(it, query.text.toString()) }
                    when {
                        all == null -> Note(stringResource(R.string.compass_passwords_unlocking))
                        all.isEmpty() -> Note(stringResource(R.string.compass_pwm_none))
                        shown.isNullOrEmpty() -> Note(stringResource(R.string.compass_pwm_no_results))
                        else -> shown.forEach { LoginRow(it) }
                    }
                }
            }
            item {
                Card(Modifier.padding(top = 16.dp, bottom = 16.dp)) {
                    Row(
                        Modifier.fillMaxWidth()
                            .heightIn(min = 56.dp)
                            .clickable { openPaymentsAndAddresses() }
                            .padding(horizontal = 16.dp, vertical = 8.dp),
                        verticalAlignment = Alignment.CenterVertically,
                    ) {
                        Text(
                            stringResource(R.string.compass_pwm_payments_addresses),
                            style = MaterialTheme.typography.bodyLarge,
                            modifier = Modifier.weight(1f),
                        )
                        Sym(R.drawable.compass_sym_chevron_right, 16f, MaterialTheme.colorScheme.onSurfaceVariant)
                    }
                }
            }
        }
    }

    @Composable
    private fun Note(text: String) {
        Text(
            text,
            style = MaterialTheme.typography.bodyMedium,
            color = MaterialTheme.colorScheme.onSurfaceVariant,
            modifier = Modifier.padding(16.dp),
        )
    }

    @Composable
    private fun SwitchRow(title: String, subtitle: String, checked: Boolean, onChange: (Boolean) -> Unit) {
        Row(
            Modifier.fillMaxWidth()
                .heightIn(min = 72.dp)
                .clickable { onChange(!checked) }
                .padding(horizontal = 16.dp, vertical = 8.dp),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(16.dp),
        ) {
            Column(Modifier.weight(1f)) {
                Text(title, style = MaterialTheme.typography.bodyLarge)
                Text(subtitle, style = MaterialTheme.typography.bodyMedium, color = MaterialTheme.colorScheme.onSurfaceVariant)
            }
            Switch(checked = checked, onCheckedChange = onChange)
        }
    }

    @Composable
    private fun LoginRow(login: Login) {
        val noUsername = stringResource(R.string.compass_passwords_no_username)
        Row(
            Modifier.fillMaxWidth()
                .heightIn(min = 64.dp)
                .clickable { select(login) }
                .padding(horizontal = 16.dp, vertical = 8.dp),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(16.dp),
        ) {
            SiteIcon(login.url.ifEmpty { login.site }, size = 24.dp)
            Column(Modifier.weight(1f)) {
                Text(
                    siteLabel(login.site),
                    style = MaterialTheme.typography.bodyLarge,
                    maxLines = 1,
                    overflow = TextOverflow.Ellipsis,
                )
                Text(
                    login.username.ifEmpty { noUsername },
                    style = MaterialTheme.typography.bodyMedium,
                    color = MaterialTheme.colorScheme.onSurfaceVariant,
                    maxLines = 1,
                    overflow = TextOverflow.Ellipsis,
                )
            }
        }
    }

    /** The selected login: its username and password, to copy, show, change or delete. */
    @Composable
    private fun Details() {
        val login = selected
        CompassSheet(open = login != null && !editing && !deleting, onDismiss = { select(null) }) {
            if (login == null) return@CompassSheet
            Column(
                Modifier.fillMaxWidth().windowInsetsPadding(WindowInsets.navigationBars).padding(horizontal = 24.dp),
                verticalArrangement = Arrangement.spacedBy(16.dp),
            ) {
                Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(12.dp)) {
                    SiteIcon(login.url.ifEmpty { login.site }, size = 28.dp)
                    Text(
                        siteLabel(login.site),
                        style = MaterialTheme.typography.titleLarge,
                        maxLines = 1,
                        overflow = TextOverflow.Ellipsis,
                    )
                }
                Field(
                    stringResource(R.string.compass_pwm_username),
                    login.username.ifEmpty { stringResource(R.string.compass_passwords_no_username) },
                ) {
                    IconAction(R.drawable.compass_sym_content_copy, stringResource(R.string.compass_pwm_copy_username)) {
                        copy(login.username, sensitive = false)
                    }
                }
                val shownPassword = password
                Field(
                    stringResource(R.string.compass_pwm_password),
                    if (revealed && shownPassword != null) shownPassword else "••••••••••",
                    monospace = revealed,
                ) {
                    IconAction(
                        R.drawable.compass_sym_visibility,
                        stringResource(if (revealed) R.string.compass_pwm_hide else R.string.compass_pwm_show),
                        active = revealed,
                    ) {
                        if (revealed) revealed = false else withPassword { revealed = true }
                    }
                    IconAction(R.drawable.compass_sym_content_copy, stringResource(R.string.compass_pwm_copy_password)) {
                        withPassword { copy(it, sensitive = true) }
                    }
                }
                Row(Modifier.fillMaxWidth().padding(bottom = 16.dp), horizontalArrangement = Arrangement.End) {
                    TextButton(onClick = { deleting = true }) {
                        Text(stringResource(R.string.compass_delete), color = MaterialTheme.colorScheme.error)
                    }
                    Spacer(Modifier.weight(1f))
                    TextButton(onClick = { withPassword { editing = true } }) {
                        Text(stringResource(R.string.compass_pwm_edit))
                    }
                }
            }
        }
        if (login != null && editing) EditDialog(login)
        if (login != null && deleting) DeleteDialog(login)
    }

    @Composable
    private fun Field(label: String, value: String, monospace: Boolean = false, actions: @Composable () -> Unit) {
        Card {
            Row(
                Modifier.fillMaxWidth().heightIn(min = 64.dp).padding(start = 16.dp, end = 4.dp, top = 8.dp, bottom = 8.dp),
                verticalAlignment = Alignment.CenterVertically,
            ) {
                Column(Modifier.weight(1f)) {
                    Text(label, style = MaterialTheme.typography.labelMedium, color = MaterialTheme.colorScheme.onSurfaceVariant)
                    Text(
                        value,
                        style = MaterialTheme.typography.bodyLarge,
                        fontFamily = if (monospace) FontFamily.Monospace else null,
                        maxLines = 2,
                        overflow = TextOverflow.Ellipsis,
                    )
                }
                actions()
            }
        }
    }

    @Composable
    private fun IconAction(icon: Int, description: String, active: Boolean = false, onClick: () -> Unit) {
        Box(
            Modifier.size(48.dp).clip(CircleShape).clickable(onClick = onClick).semantics { contentDescription = description },
            contentAlignment = Alignment.Center,
        ) {
            Sym(
                icon,
                20f,
                if (active) MaterialTheme.colorScheme.primary else MaterialTheme.colorScheme.onSurfaceVariant,
            )
        }
    }

    @Composable
    private fun EditDialog(login: Login) {
        val field = remember(login.index) { TextFieldState(password ?: "") }
        AlertDialog(
            onDismissRequest = { editing = false },
            title = { Text(stringResource(R.string.compass_pwm_edit)) },
            text = {
                Column(verticalArrangement = Arrangement.spacedBy(8.dp)) {
                    Text(
                        siteLabel(login.site) + " · " + login.username,
                        style = MaterialTheme.typography.bodyMedium,
                        color = MaterialTheme.colorScheme.onSurfaceVariant,
                    )
                    OutlinedTextField(
                        state = field,
                        label = { Text(stringResource(R.string.compass_pwm_new_password)) },
                        lineLimits = TextFieldLineLimits.SingleLine,
                        textStyle = MaterialTheme.typography.bodyLarge.copy(fontFamily = FontFamily.Monospace),
                        modifier = Modifier.fillMaxWidth(),
                    )
                }
            },
            confirmButton = {
                val value = field.text.toString()
                TextButton(
                    enabled = value.isNotEmpty() && value != password,
                    onClick = {
                        bridge?.updatePassword(login.index, value)
                        select(null)
                    },
                ) {
                    Text(stringResource(R.string.compass_save))
                }
            },
            dismissButton = { TextButton(onClick = { editing = false }) { Text(stringResource(R.string.compass_cancel)) } },
        )
    }

    @Composable
    private fun DeleteDialog(login: Login) {
        AlertDialog(
            onDismissRequest = { deleting = false },
            title = { Text(stringResource(R.string.compass_pwm_delete_title)) },
            text = { Text(stringResource(R.string.compass_pwm_delete_message, siteLabel(login.site))) },
            confirmButton = {
                TextButton(
                    onClick = {
                        bridge?.remove(login.index)
                        select(null)
                    }
                ) {
                    Text(stringResource(R.string.compass_delete), color = MaterialTheme.colorScheme.error)
                }
            },
            dismissButton = { TextButton(onClick = { deleting = false }) { Text(stringResource(R.string.compass_cancel)) } },
        )
    }
}
