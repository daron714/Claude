package com.paperhome.launcher.ui

import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.lightColorScheme
import androidx.compose.runtime.Composable
import androidx.compose.ui.graphics.Color

// Paper Home palette — flat ink-on-paper, tuned for the Kaleido 3 panel.
// E Ink has no meaningful dark mode on this hardware, so the theme stays "paper".
// High-contrast e-ink palette. Kaleido 3 dims everything through its color
// filter, so muted grays and colors disappear — legibility demands black on white.
val Paper = Color(0xFFFFFFFF)   // pure white — maximum contrast
val Ink = Color(0xFF000000)     // pure black text
val Ink2 = Color(0xFF242320)    // dark secondary text (still near-black)
val Ink3 = Color(0xFF3A3833)    // labels — dark enough to actually read on e-ink
val Line = Color(0xFF1A1917)    // strong near-black borders (clearly visible)
val Faint = Color(0xFFBDBAB1)   // light gray — ONLY for inactive tracks/dots
val Accent = Color(0xFF000000)  // black emphasis — muted color washes out on Kaleido

private val PaperColors = lightColorScheme(
    background = Paper,
    surface = Paper,
    onBackground = Ink,
    onSurface = Ink,
    primary = Accent,
)

@Composable
fun PaperHomeTheme(content: @Composable () -> Unit) {
    MaterialTheme(colorScheme = PaperColors, content = content)
}
