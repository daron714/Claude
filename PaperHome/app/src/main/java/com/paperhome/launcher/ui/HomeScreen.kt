package com.paperhome.launcher.ui

import android.text.format.DateFormat
import androidx.compose.foundation.clickable
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.paperhome.launcher.AppInfo
import com.paperhome.launcher.AppRepository
import kotlinx.coroutines.delay
import java.util.Calendar

// --- EDIT ME: dock favorites, by package name. Missing ones are silently skipped. ---
private val FAVORITE_PACKAGES = listOf(
    "com.onyx.kreader",        // Boox NeoReader
    "org.koreader.launcher",   // KOReader
    "com.foobnix.pdf.reader",  // Librera (example)
    "com.android.settings"     // Settings
)

@Composable
fun HomeScreen() {
    val context = LocalContext.current

    var apps by remember { mutableStateOf<List<AppInfo>>(emptyList()) }
    LaunchedEffect(Unit) {
        apps = AppRepository.loadApps(context)
    }

    // Lightweight clock: refresh every 10s (cheap; good enough for a minute display).
    var now by remember { mutableStateOf(Calendar.getInstance()) }
    LaunchedEffect(Unit) {
        while (true) {
            now = Calendar.getInstance()
            delay(10_000)
        }
    }

    val is24 = DateFormat.is24HourFormat(context)
    val timeText = DateFormat.format(if (is24) "HH:mm" else "h:mm", now).toString()
    val dateText = DateFormat.format("EEEE, d MMM", now).toString()

    val favorites = remember(apps) {
        FAVORITE_PACKAGES.mapNotNull { pkg -> apps.find { it.packageName == pkg } }
    }

    Surface(modifier = Modifier.fillMaxSize(), color = Paper) {
        Column(
            modifier = Modifier
                .fillMaxSize()
                .padding(horizontal = 24.dp)
                .padding(top = 28.dp, bottom = 16.dp)
        ) {
            // --- Header: date + serif clock ---
            Text(
                text = dateText.uppercase(),
                color = Ink3,
                fontSize = 12.sp,
                letterSpacing = 2.sp,
                fontWeight = FontWeight.Medium
            )
            Spacer(Modifier.height(4.dp))
            Text(
                text = timeText,
                color = Ink,
                fontFamily = FontFamily.Serif,
                fontSize = 56.sp,
                fontWeight = FontWeight.Normal
            )

            Spacer(Modifier.height(24.dp))
            Text(
                text = "LIBRARY",
                color = Ink3,
                fontSize = 11.sp,
                letterSpacing = 2.sp,
                fontWeight = FontWeight.Medium
            )
            Spacer(Modifier.height(4.dp))

            // --- The app list (fills remaining space, scrolls) ---
            LazyColumn(modifier = Modifier.weight(1f)) {
                items(apps, key = { it.packageName }) { app ->
                    AppRow(app.label) { AppRepository.launch(context, app.packageName) }
                }
            }

            // --- Dock of favorites ---
            if (favorites.isNotEmpty()) {
                HorizontalDivider(thickness = 1.dp, color = Line)
                Spacer(Modifier.height(10.dp))
                Row(
                    modifier = Modifier.fillMaxWidth(),
                    horizontalArrangement = Arrangement.SpaceBetween
                ) {
                    favorites.take(5).forEach { fav ->
                        DockItem(fav.label) { AppRepository.launch(context, fav.packageName) }
                    }
                }
            }
        }
    }
}

@Composable
private fun AppRow(label: String, onClick: () -> Unit) {
    // No ripple: ripple animations ghost badly on e-ink.
    val interaction = remember { MutableInteractionSource() }
    Text(
        text = label,
        color = Ink,
        fontSize = 19.sp,
        maxLines = 1,
        overflow = TextOverflow.Ellipsis,
        modifier = Modifier
            .fillMaxWidth()
            .clickable(interactionSource = interaction, indication = null, onClick = onClick)
            .padding(vertical = 11.dp)
    )
}

@Composable
private fun DockItem(label: String, onClick: () -> Unit) {
    val interaction = remember { MutableInteractionSource() }
    Text(
        text = label,
        color = Ink2,
        fontSize = 13.sp,
        maxLines = 1,
        modifier = Modifier
            .clickable(interactionSource = interaction, indication = null, onClick = onClick)
            .padding(horizontal = 4.dp, vertical = 6.dp)
    )
}
